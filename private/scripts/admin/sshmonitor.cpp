#include <algorithm>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <iomanip>
#include <iostream>
#include <map>
#include <limits>
#include <set>
#include <poll.h>
#include <pwd.h>
#include <sstream>
#include <string>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

using namespace std;

// ============================================================
// THE DAEMON - SSH MONITOR V2
// Fedora/OpenSSH process layout assumed by this implementation:
//   PID 1: sshd
//   root child: "sshd-session: USER [postauth]" (connection leader)
//   player child: "sshd-session: USER@..." (session process)
// Enforcement targets only the verified player-owned child.
// ============================================================

enum class Mode { MONITOR, ENFORCE };
enum class TerminationResult { SIGNAL_SENT, ALREADY_EXITED, FAILED };

struct Config {
    Mode mode = Mode::MONITOR;
    int intervalSeconds = 2;
    int terminationTimeoutMs = 1000;
    bool once = false;
    string logFile;
};

struct Process {
    pid_t pid = -1;
    pid_t ppid = -1;
    uid_t uid = 0;
    char state = '?';
    uint64_t startTicks = 0;
    string command;
};

struct Connection {
    pid_t leaderPid = -1;
    uint64_t leaderStart = 0;
    pid_t childPid = -1;
    uint64_t childStart = 0;
    uid_t uid = 0;
    string username;
    bool childFound = false;
};

struct PendingTermination {
    string key;
    string username;
    pid_t pid = -1;
    int pidfd = -1;
};

static const string PROCESS_PREFIX = "sshd-session: ";
static const string POSTAUTH_SUFFIX = " [postauth]";
static volatile sig_atomic_t g_stopRequested = 0;

void handleStopSignal(int) {
    g_stopRequested = 1;
}

// Clear and redraw the visible dashboard. In continuous interactive mode,
// TerminalSession places the dashboard in the terminal's alternate screen
// buffer so refreshes do not accumulate in the normal scrollback history.
void clearTerminalScreen() {
    if (!isatty(STDOUT_FILENO))
        return;

    const char* term = getenv("TERM");
    if (term != nullptr && string(term) == "dumb")
        return;

    // Erase the current display and move the cursor to the top-left.
    cout << "\033[2J\033[H";
    cout.flush();
}

class TerminalSession {
public:
    explicit TerminalSession(bool once) {
        const char* term = getenv("TERM");
        active_ = !once && isatty(STDOUT_FILENO) &&
                  term != nullptr && string(term) != "dumb";

        if (active_) {
            // 1049 saves the normal screen, switches to an alternate screen,
            // and gives the monitor a clean, fixed display area.
            cout << "\033[?1049h\033[?25l\033[2J\033[H";
            cout.flush();
        }
    }

    ~TerminalSession() {
        if (active_) {
            // Restore cursor visibility and the user's original terminal.
            cout << "\033[?25h\033[?1049l";
            cout.flush();
        }
    }

    TerminalSession(const TerminalSession&) = delete;
    TerminalSession& operator=(const TerminalSession&) = delete;

private:
    bool active_ = false;
};

string trim(const string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == string::npos) return "";
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

string timestamp() {
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    ostringstream out;
    out << put_time(&local, "%Y-%m-%d %H:%M:%S");
    return out.str();
}

string processKey(pid_t pid, uint64_t startTicks) {
    return to_string(pid) + ":" + to_string(startTicks);
}

void logEvent(const Config& config, const string& message) {
    const string line = "[" + timestamp() + "] " + message + "\n";
    cerr << trim(line) << '\n';

    if (config.logFile.empty()) return;

    const int fd = open(config.logFile.c_str(),
                        O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                        0640);
    if (fd == -1) {
        cerr << "[ERROR] Cannot open log file '" << config.logFile
             << "': " << strerror(errno) << '\n';
        return;
    }

    size_t written = 0;
    while (written < line.size()) {
        const ssize_t n = write(fd, line.data() + written,
                                line.size() - written);
        if (n > 0) {
            written += static_cast<size_t>(n);
            continue;
        }
        if (n == -1 && errno == EINTR) continue;
        cerr << "[ERROR] Log write failed: " << strerror(errno) << '\n';
        break;
    }
    close(fd);
}

bool readFile(const string& path, string& output) {
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return false;

    output.clear();
    char buffer[4096];
    while (true) {
        const size_t n = fread(buffer, 1, sizeof(buffer), file);
        if (n > 0) output.append(buffer, n);
        if (n < sizeof(buffer)) {
            const bool ok = !ferror(file);
            fclose(file);
            return ok;
        }
    }
}

bool parseProcStat(const string& statData, Process& process) {
    // comm is parenthesized and may itself contain spaces or ')'.
    const size_t closing = statData.rfind(')');
    if (closing == string::npos || closing + 2 >= statData.size())
        return false;

    istringstream input(statData.substr(closing + 1));
    vector<string> fields;
    string field;
    while (input >> field) fields.push_back(field);

    // After comm: 0=state, 1=ppid, 19=starttime (field 22 overall).
    if (fields.size() <= 19 || fields[0].size() != 1) return false;

    try {
        process.state = fields[0][0];
        process.ppid = static_cast<pid_t>(stol(fields[1]));
        process.startTicks = stoull(fields[19]);
    } catch (...) {
        return false;
    }
    return true;
}

bool readProcess(pid_t pid, Process& process) {
    const string base = "/proc/" + to_string(pid);
    string statBefore;
    if (!readFile(base + "/stat", statBefore)) return false;

    Process candidate;
    candidate.pid = pid;
    if (!parseProcStat(statBefore, candidate)) return false;

    string statusData;
    if (!readFile(base + "/status", statusData)) return false;

    bool uidFound = false;
    istringstream status(statusData);
    string line;
    while (getline(status, line)) {
        if (line.rfind("Uid:", 0) != 0) continue;
        istringstream values(line.substr(4));
        unsigned long realUid = 0;
        if (!(values >> realUid)) return false;
        candidate.uid = static_cast<uid_t>(realUid);
        uidFound = true;
        break;
    }
    if (!uidFound) return false;

    string commandData;
    // cmdline may be empty for a zombie; that is not a read failure.
    if (!readFile(base + "/cmdline", commandData)) return false;
    replace(commandData.begin(), commandData.end(), '\0', ' ');
    candidate.command = trim(commandData);

    // Confirm the PID did not exit and get reused while files were read.
    string statAfter;
    if (!readFile(base + "/stat", statAfter)) return false;
    Process after;
    if (!parseProcStat(statAfter, after)) return false;
    if (after.startTicks != candidate.startTicks) return false;
    // Use the latest state/parent data, not the earlier pre-read values.
    candidate.state = after.state;
    candidate.ppid = after.ppid;

    process = std::move(candidate);
    return true;
}

bool getProcesses(vector<Process>& processes, string& error) {
    processes.clear();
    DIR* directory = opendir("/proc");
    if (!directory) {
        error = string("opendir(/proc) failed: ") + strerror(errno);
        return false;
    }

    dirent* entry = nullptr;
    while (true) {
        errno = 0;
        entry = readdir(directory);
        if (entry == nullptr) {
            if (errno != 0) {
                error = string("readdir(/proc) failed: ") + strerror(errno);
                closedir(directory);
                return false;
            }
            break;
        }
        const char* name = entry->d_name;
        if (!name || !*name) continue;

        bool numeric = true;
        for (const unsigned char* p =
                 reinterpret_cast<const unsigned char*>(name); *p; ++p) {
            if (!isdigit(*p)) {
                numeric = false;
                break;
            }
        }
        if (!numeric) continue;

        char* end = nullptr;
        errno = 0;
        const long parsed = strtol(name, &end, 10);
        if (errno != 0 || !end || *end != '\0' || parsed <= 0 ||
            parsed > numeric_limits<pid_t>::max())
            continue;

        Process process;
        if (readProcess(static_cast<pid_t>(parsed), process))
            processes.push_back(std::move(process));
        // Individual /proc entries can disappear during enumeration. That is
        // a normal process race, not a failed whole-system snapshot.
    }

    closedir(directory);
    return true;
}

bool isActiveProcess(const Process& process) {
    return process.state != 'Z' && process.state != 'X';
}

bool extractPostauthUsername(const string& command, string& username) {
    if (command.rfind(PROCESS_PREFIX, 0) != 0) return false;
    if (command.size() <= PROCESS_PREFIX.size() + POSTAUTH_SUFFIX.size())
        return false;
    if (command.compare(command.size() - POSTAUTH_SUFFIX.size(),
                        POSTAUTH_SUFFIX.size(), POSTAUTH_SUFFIX) != 0)
        return false;

    username = command.substr(PROCESS_PREFIX.size(),
                              command.size() - PROCESS_PREFIX.size() -
                                  POSTAUTH_SUFFIX.size());
    return !username.empty() &&
           username.find_first_of(" \t\r\n") == string::npos;
}

bool isGameMember(uid_t uid, gid_t gameGid) {
    struct passwd* account = getpwuid(uid);
    if (!account) return false;
    if (account->pw_gid == gameGid) return true;

    const string username = account->pw_name;
    int count = 16;
    vector<gid_t> groups(static_cast<size_t>(count));
    int result = getgrouplist(username.c_str(), account->pw_gid,
                              groups.data(), &count);
    if (result == -1 && count > 0) {
        groups.resize(static_cast<size_t>(count));
        result = getgrouplist(username.c_str(), account->pw_gid,
                              groups.data(), &count);
    }
    if (result == -1 || count < 0) return false;
    groups.resize(static_cast<size_t>(count));
    return find(groups.begin(), groups.end(), gameGid) != groups.end();
}

bool findPlayerChild(const Connection& connection,
                     const vector<Process>& processes,
                     Connection& result) {
    const string expectedPrefix = PROCESS_PREFIX + connection.username + "@";
    int matches = 0;
    Connection candidate = connection;

    for (const Process& process : processes) {
        if (!isActiveProcess(process)) continue;
        if (process.ppid != connection.leaderPid) continue;
        if (process.uid != connection.uid) continue;
        if (process.command.rfind(expectedPrefix, 0) != 0) continue;

        candidate.childPid = process.pid;
        candidate.childStart = process.startTicks;
        candidate.childFound = true;
        ++matches;
    }

    if (matches != 1) return false;
    result = candidate;
    return true;
}

map<string, vector<Connection>> discoverConnections(
    const vector<Process>& processes, gid_t gameGid) {
    map<string, vector<Connection>> sessions;

    for (const Process& process : processes) {
        if (!isActiveProcess(process)) continue;
        if (process.uid != 0 || process.ppid != 1) continue;

        string username;
        if (!extractPostauthUsername(process.command, username)) continue;

        struct passwd* account = getpwnam(username.c_str());
        if (!account) continue;
        const uid_t playerUid = account->pw_uid;
        if (!isGameMember(playerUid, gameGid)) continue;

        Connection connection;
        connection.leaderPid = process.pid;
        connection.leaderStart = process.startTicks;
        connection.uid = playerUid;
        connection.username = username;

        Connection child;
        if (findPlayerChild(connection, processes, child)) {
            connection.childPid = child.childPid;
            connection.childStart = child.childStart;
            connection.childFound = true;
        }
        sessions[username].push_back(std::move(connection));
    }

    // Preserve the oldest authenticated connection for each account.
    for (auto& item : sessions) {
        auto& connections = item.second;
        sort(connections.begin(), connections.end(),
             [](const Connection& a, const Connection& b) {
                 if (a.leaderStart != b.leaderStart)
                     return a.leaderStart < b.leaderStart;
                 return a.leaderPid < b.leaderPid;
             });
    }
    return sessions;
}

string expectedChildCommandPrefix(const Connection& connection) {
    return PROCESS_PREFIX + connection.username + "@";
}

TerminationResult terminatePlayerSession(const Connection& connection,
                                         string& error,
                                         int& retainedPidfd) {
    retainedPidfd = -1;
#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
    if (!connection.childFound) {
        error = "No uniquely-associated player SSH child";
        return TerminationResult::FAILED;
    }

    const int pidfd = static_cast<int>(
        syscall(SYS_pidfd_open, connection.childPid, 0));
    if (pidfd == -1) {
        const int savedErrno = errno;
        if (savedErrno == ESRCH) return TerminationResult::ALREADY_EXITED;
        error = string("pidfd_open failed: ") + strerror(savedErrno);
        return TerminationResult::FAILED;
    }

    Process current;
    if (!readProcess(connection.childPid, current)) {
        // The pidfd still refers to the original process. Probe it to
        // distinguish an exit race from an unreadable live process.
        const int probe = static_cast<int>(
            syscall(SYS_pidfd_send_signal, pidfd, 0, nullptr, 0));
        const int probeErrno = errno;
        close(pidfd);
        if (probe == -1 && probeErrno == ESRCH)
            return TerminationResult::ALREADY_EXITED;
        error = "Could not revalidate process identity; signal withheld";
        return TerminationResult::FAILED;
    }

    if (!isActiveProcess(current)) {
        close(pidfd);
        return TerminationResult::ALREADY_EXITED;
    }

    if (current.startTicks != connection.childStart ||
        current.ppid != connection.leaderPid ||
        current.uid != connection.uid ||
        current.command.rfind(expectedChildCommandPrefix(connection), 0) != 0) {
        close(pidfd);
        error = "Process identity changed; refusing to signal";
        return TerminationResult::FAILED;
    }

    const int result = static_cast<int>(
        syscall(SYS_pidfd_send_signal, pidfd, SIGTERM, nullptr, 0));
    const int savedErrno = errno;
    if (result == -1) {
        close(pidfd);
        if (savedErrno == ESRCH) return TerminationResult::ALREADY_EXITED;
        error = string("pidfd_send_signal(SIGTERM) failed: ") +
                strerror(savedErrno);
        return TerminationResult::FAILED;
    }

    // Caller polls this pidfd to verify exit; it must close it afterwards.
    retainedPidfd = pidfd;
    return TerminationResult::SIGNAL_SENT;
#else
    (void)connection;
    error = "This build lacks pidfd_open/pidfd_send_signal syscall numbers";
    return TerminationResult::FAILED;
#endif
}

void waitForTerminations(vector<PendingTermination>& pending,
                         int timeoutMs, const Config& config) {
    if (pending.empty()) return;
    const auto deadline = chrono::steady_clock::now() +
                          chrono::milliseconds(timeoutMs);

    while (!pending.empty()) {
        const auto now = chrono::steady_clock::now();
        if (now >= deadline) break;

        vector<pollfd> descriptors;
        vector<size_t> indices;
        descriptors.reserve(pending.size());
        indices.reserve(pending.size());
        for (size_t i = 0; i < pending.size(); ++i) {
            if (pending[i].pidfd < 0) continue;
            pollfd pfd{};
            pfd.fd = pending[i].pidfd;
            pfd.events = POLLIN;
            descriptors.push_back(pfd);
            indices.push_back(i);
        }
        if (descriptors.empty()) break;

        const auto remaining = chrono::duration_cast<chrono::milliseconds>(
            deadline - now).count();
        const int waitMs = static_cast<int>(max<int64_t>(1, remaining));
        const int result = poll(descriptors.data(), descriptors.size(), waitMs);

        if (result == -1) {
            if (errno == EINTR) continue;
            logEvent(config, string("WARNING: poll(pidfd) failed: ") +
                               strerror(errno));
            break;
        }
        if (result == 0) break;

        for (size_t j = 0; j < descriptors.size(); ++j) {
            if (descriptors[j].revents == 0) continue;
            const size_t index = indices[j];
            if (pending[index].pidfd >= 0) {
                close(pending[index].pidfd);
                pending[index].pidfd = -1;
            }
            logEvent(config, "SESSION EXIT OBSERVED: user=" +
                               pending[index].username + " pid=" +
                               to_string(pending[index].pid));
        }

        pending.erase(remove_if(pending.begin(), pending.end(),
                                [](const PendingTermination& item) {
                                    return item.pidfd < 0;
                                }), pending.end());
    }

    // A timeout means SIGTERM was delivered but exit was not observed in
    // the configured window. Keep the signalled key to avoid signal spam.
    for (PendingTermination& item : pending) {
        if (item.pidfd >= 0) close(item.pidfd);
        item.pidfd = -1;
        logEvent(config, "TERMINATION TIMEOUT: user=" + item.username +
                           " pid=" + to_string(item.pid) +
                           " signal=SIGTERM");
    }
    pending.clear();
}

bool snapshotProcesses(vector<Process>& processes, const Config& config,
                       const string& phase) {
    string error;
    if (getProcesses(processes, error)) return true;
    logEvent(config, "ERROR: process snapshot failed during " + phase +
                       ": " + error + "; enforcement skipped");
    return false;
}

void displaySnapshotError(const Config& config, const string& phase) {
    clearTerminalScreen();
    cout << "============================================\n";
    cout << "          THE DAEMON - SSH MONITOR V2\n";
    cout << "============================================\n";
    cout << "Time: " << timestamp() << '\n';
    cout << "Mode: " << (config.mode == Mode::MONITOR ? "MONITOR ONLY" :
                                                   "ENFORCEMENT") << '\n';
    cout << "Snapshot unavailable during: " << phase << '\n';
    cout << "No new enforcement action was taken from this failed snapshot.\n";
    cout.flush();
}

void runScan(const Config& config, set<string>& signalled, gid_t gameGid) {
    vector<Process> processes;
    if (!snapshotProcesses(processes, config, "initial discovery")) {
        displaySnapshotError(config, "initial discovery");
        return;
    }

    auto sessions = discoverConnections(processes, gameGid);
    vector<PendingTermination> pending;

    if (config.mode == Mode::ENFORCE) {
        for (const auto& item : sessions) {
            const string& username = item.first;
            const vector<Connection>& connections = item.second;
            if (connections.size() <= 1) continue;

            const Connection& original = connections.front();
            const bool allMapped = all_of(
                connections.begin(), connections.end(),
                [](const Connection& connection) {
                    return connection.childFound;
                });

            // If any mapping is missing/ambiguous, fail closed for this user.
            if (!allMapped) {
                logEvent(config, "ENFORCEMENT DEFERRED: user=" + username +
                                   " reason=one-or-more-session-mappings-unavailable");
                continue;
            }

            for (size_t i = 1; i < connections.size(); ++i) {
                const Connection& duplicate = connections[i];
                const string key = processKey(duplicate.childPid,
                                              duplicate.childStart);
                if (signalled.count(key) != 0) continue;

                string error;
                int pidfd = -1;
                const TerminationResult result =
                    terminatePlayerSession(duplicate, error, pidfd);

                switch (result) {
                    case TerminationResult::SIGNAL_SENT:
                        signalled.insert(key);
                        pending.push_back({key, username,
                                           duplicate.childPid, pidfd});
                        logEvent(config, "DUPLICATE ENFORCED: user=" + username +
                                           " leader_pid=" +
                                           to_string(duplicate.leaderPid) +
                                           " player_pid=" +
                                           to_string(duplicate.childPid) +
                                           " preserved_leader_pid=" +
                                           to_string(original.leaderPid) +
                                           " signal=SIGTERM");
                        break;
                    case TerminationResult::ALREADY_EXITED:
                        logEvent(config, "DUPLICATE ALREADY EXITED: user=" +
                                           username + " player_pid=" +
                                           to_string(duplicate.childPid));
                        break;
                    case TerminationResult::FAILED:
                        logEvent(config, "ENFORCEMENT FAILED: user=" + username +
                                           " player_pid=" +
                                           to_string(duplicate.childPid) +
                                           " reason=" + error);
                        break;
                }
            }
        }
    }

    waitForTerminations(pending, config.terminationTimeoutMs, config);

    // Re-scan after enforcement. The dashboard must never use the stale
    // pre-signal snapshot for its active connection totals.
    if (!snapshotProcesses(processes, config, "post-enforcement refresh")) {
        displaySnapshotError(config, "post-enforcement refresh");
        return;
    }
    sessions = discoverConnections(processes, gameGid);

    // Clear suppression entries only when the exact task is gone or zombie.
    for (auto it = signalled.begin(); it != signalled.end();) {
        bool active = false;
        for (const Process& process : processes) {
            if (*it == processKey(process.pid, process.startTicks) &&
                isActiveProcess(process)) {
                active = true;
                break;
            }
        }
        if (!active) it = signalled.erase(it);
        else ++it;
    }

    clearTerminalScreen();
    cout << "============================================\n";
    cout << "          THE DAEMON - SSH MONITOR V2\n";
    cout << "============================================\n";
    cout << "Time: " << timestamp() << '\n';
    cout << "Mode: " << (config.mode == Mode::MONITOR ? "MONITOR ONLY" :
                                                   "ENFORCEMENT") << '\n';
    cout << "--------------------------------------------\n";
    cout << left << setw(15) << "USER" << setw(10) << "COUNT"
         << setw(20) << "STATUS" << "CONNECTION PIDS\n";
    cout << "--------------------------------------------\n";

    size_t totalUsers = 0;
    size_t totalConnections = 0;
    size_t duplicateUsers = 0;

    for (const auto& item : sessions) {
        const string& username = item.first;
        const vector<Connection>& connections = item.second;
        if (connections.empty()) continue;

        ++totalUsers;
        totalConnections += connections.size();
        const bool duplicate = connections.size() > 1;
        if (duplicate) ++duplicateUsers;

        string status = "OK";
        if (duplicate) {
            const bool waiting = any_of(
                connections.begin() + 1, connections.end(),
                [](const Connection& connection) {
                    return !connection.childFound;
                });
            const size_t signalledDuplicates = static_cast<size_t>(count_if(
                connections.begin() + 1, connections.end(),
                [&](const Connection& connection) {
                    return connection.childFound &&
                           signalled.count(processKey(connection.childPid,
                                                      connection.childStart)) > 0;
                }));
            const size_t duplicateCount = connections.size() - 1;
            if (waiting) status = "WAITING";
            else if (signalledDuplicates == duplicateCount)
                status = "TERMINATING";
            else if (signalledDuplicates > 0)
                status = "PARTIAL";
            else status = "DUPLICATE";
        }

        cout << left << setw(15) << username
             << setw(10) << connections.size()
             << setw(20) << status;
        for (const Connection& connection : connections) {
            cout << connection.leaderPid << "->";
            if (connection.childFound) cout << connection.childPid;
            else cout << '?';
            cout << ' ';
        }
        cout << '\n';
        if (duplicate) {
            cout << "  Original connection: "
                 << connections.front().leaderPid << '\n';
        }
    }

    cout << "--------------------------------------------\n";
    cout << "Active users:       " << totalUsers << '\n';
    cout << "Active connections: " << totalConnections << '\n';
    cout << "Duplicate users:    " << duplicateUsers << '\n';
    cout << "Refresh interval:   " << config.intervalSeconds << " seconds\n";
    cout << "============================================\n";
    cout.flush();
}

bool parsePositiveInt(const string& value, int minValue, int maxValue,
                      int& output) {
    if (value.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const long parsed = strtol(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0' ||
        parsed < minValue || parsed > maxValue)
        return false;
    output = static_cast<int>(parsed);
    return true;
}

void printHelp(const char* program) {
    cout << "The Daemon - SSHMonitor V2\n\n"
         << "Usage: " << program << " [options]\n\n"
         << "Options:\n"
         << "  --mode monitor       Detect duplicate sessions only\n"
         << "  --mode enforce       Terminate duplicate sessions with SIGTERM\n"
         << "  --interval N         Refresh interval (1-60 seconds; default 2)\n"
         << "  --timeout-ms N       Wait for SIGTERM exit (100-10000; default 1000)\n"
         << "  --log-file PATH      Append events to PATH\n"
         << "  --once               Run one scan and exit\n"
         << "  --help               Show this help\n\n"
         << "Examples:\n"
         << "  " << program << " --mode monitor\n"
         << "  sudo " << program << " --mode enforce --interval 2 \\\n--log-file /var/log/daemon-sshmonitor.log\n";
}

bool parseArguments(int argc, char* argv[], Config& config) {
    for (int i = 1; i < argc; ++i) {
        const string arg = argv[i];
        if (arg == "--help") {
            printHelp(argv[0]);
            exit(0);
        } else if (arg == "--once") {
            config.once = true;
        } else if (arg == "--mode") {
            if (++i >= argc) return false;
            const string mode = argv[i];
            if (mode == "monitor") config.mode = Mode::MONITOR;
            else if (mode == "enforce") config.mode = Mode::ENFORCE;
            else return false;
        } else if (arg == "--interval") {
            if (++i >= argc ||
                !parsePositiveInt(argv[i], 1, 60, config.intervalSeconds))
                return false;
        } else if (arg == "--timeout-ms") {
            if (++i >= argc ||
                !parsePositiveInt(argv[i], 100, 10000,
                                  config.terminationTimeoutMs))
                return false;
        } else if (arg == "--log-file") {
            if (++i >= argc || string(argv[i]).empty()) return false;
            config.logFile = argv[i];
        } else {
            cerr << "Unknown option: " << arg << '\n';
            return false;
        }
    }
    return true;
}

int main(int argc, char* argv[]) {
    Config config;
    if (!parseArguments(argc, argv, config)) {
        cerr << "Invalid arguments. Use --help.\n";
        return 1;
    }

    if (config.mode == Mode::ENFORCE && geteuid() != 0) {
        cerr << "[ERROR] Enforcement mode must run as root.\n";
        return 1;
    }

    struct group* gameGroup = getgrnam("game");
    if (!gameGroup) {
        cerr << "[ERROR] Linux group 'game' does not exist.\n";
        return 1;
    }
    const gid_t gameGid = gameGroup->gr_gid;

    struct sigaction action{};
    action.sa_handler = handleStopSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    if (sigaction(SIGINT, &action, nullptr) == -1 ||
        sigaction(SIGTERM, &action, nullptr) == -1) {
        cerr << "[ERROR] Could not install shutdown signal handlers: "
             << strerror(errno) << '\n';
        return 1;
    }

    // Keep continuous interactive monitoring in the alternate screen buffer.
    // --once and redirected output retain ordinary terminal/file behaviour.
    TerminalSession terminalSession(config.once);

    cout << "[INIT] SSHMonitor V2 starting...\n"
         << "[INIT] Mode: "
         << (config.mode == Mode::MONITOR ? "MONITOR" : "ENFORCE") << '\n'
         << "[INIT] Interval: " << config.intervalSeconds << " seconds\n"
         << "[INIT] Termination wait: " << config.terminationTimeoutMs
         << " ms\n"
         << "[INIT] Monitoring group: game\n";
    cout.flush();

    set<string> signalled;
    do {
        if (g_stopRequested) break;
        runScan(config, signalled, gameGid);
        if (config.once || g_stopRequested) break;

        unsigned int remaining = static_cast<unsigned int>(config.intervalSeconds);
        while (remaining > 0 && !g_stopRequested)
            remaining = sleep(remaining);
    } while (!g_stopRequested);

    cout << "[EXIT] SSHMonitor stopped cleanly.\n";
    return 0;
}

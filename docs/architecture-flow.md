# Player Interaction & Architecture Flow

This document traces every layer of how a player interacts with **The Daemon (`TheDaemon`)**—from SSH connection and PAM enforcement inside the Docker container through shell startup, filesystem exploration, level-specific mechanics, SUID privilege boundaries, and SQLite progression.

---

## 1. End-to-End Player Architecture Flow

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNqFV3tv2zgS_yoD_dG6Vyt-JH0ZSG9Tx22Ma1LDdra7axYCQ40tXihSR1JOjG6_-2FI-ZFstosAyWg4nN9w3vmeCJNjMkiWytyJglsP83OmAQAmim_QLlgSCZjNLmCoJGrPkm-Qpu__ZIlzBdQO7S-FcR7SCvr9fp8lf8K5EbdoJ8b6BUviB1yQDLGCFKTvYWi051Kj3bJZ8i2C7-8TEmGfL1jypUJNZpxzLI2GlnNFDuk5pPiCMT1BW0o_NcZ_NiupQZs2XDucnF3CBh1j-srAfDjp_Nbrdea11qjgo7F33OZSrwJyxCawgDo5u6Tnn13CM4gqz4QwtfYkz_S7bpoHQ46E0csBlPxekZSDHiyNhV9WvETGdO3LagAdW-sOkdCyxvhBILuvX5-82D2akAj3A3fFzPPgu7H2aLnwco2BD-GgrhjTHfSic8NdYQWIAsWtg5U1dQXPCfg5Y9qZ2gp0ECSJ2Tlq5FsnJw1whN5BBgMuuM1RS71asGRWoFJ7DmN6ZpYengUW1EqW0jtopTX0X7UhXUK_e_K222ZMp2t41T_pv33bhtTB2967fhtSAd02pBp63f4JBW1--eV6fvqu24WWRZ4brTZ7h-xQg1Vj7a2JLrEGJhYdas-9NJox_cEYDw7_V6MW2Iaz2XA8hpWSXhSgzMpQ_L-iEqbENkxrha4NQ1OWXOeuDXNrNjCxRplVTSG749Jnt7iB1lLVrkAHzudSH3osWhHtkn6okOu6WrAky0SkM4VrVL3jTC4zjZhjTr7zpiJlXCFIX3DBsztONnZAWKOhA5QWznOPOy8c6N_hfTY8p-Bcj88H0DGVj-G9kbpThXLtKMPzaAJcz0ZTxnTrv7XzmTNqjflp9-FbosagnoghpdN3llTWrCw6dyRMWSn0mMPpKfT-zZIf8eZOuGkIv6Oj8v_ESxw2VxYswXsUT1tJ39lWOdkodYGWMoqKBLCWOSytKWH_nH16PAa_MoQ922jxmQQXLLFuowWkVlWeSjpHgoE01SZVUt86SFO8F6rO8bTgrqCi2lkZwFz881uH2lWnMCV2Gm-KwtxpSKfBuwP6BS9BFKXJ4U23-1B2YqX2MBuOrkaHfWZraHD7FJcWXbG1PMtsZDQx7FHyhGiv0De8Z3s609Rrto451BVjStRIr7-zZFahkFxFFlwYc7sPZiPVuDNKvIHWtc7R3hmr8hfk4M9vRnq9YMnovqL-_OvZNOud9vr9diD7p73u8T5ET6ns9aA1L6zUXEgeVfZ6UWeWoeY3Cpvi6WWltNZYxvQU12gd5iBi1QJXkjt08BK85RWU6BxfUfr9FPoYWuNQdw3uccTdd8ht1Tp0Thp9FLKi4PbG1Da7RazQQppKLT3Fm2q29S9ofqihOfRO5g-L-4aLW2rNOoc4Mf7OyC--QBuZoY6ujC25iiZek2r4_AbW3Lo25NKRo8h1EJ1EPbfpPfQw4NbLJRfeHeRciB2Ns-DwQBxHYgcVR581ZUXzZ8hFgTlMZr2Gx5j2BTYTeEHD_xssxmqtYABXvMRvkEsL6fsD0Hgx6B3dV8pYjNlD1EGhwFdjb13FBTUC5doguG_DUuq8Dc5bqVeOPhVChbZ0bUAvjvbDcw8y1s7bYUkNUhJZCxoSNAE6taPOKLgKTejB6ROKpkhtJ2qygYZWGMJ3llchEd7DI5VR7MVT2j7JNdZV1LYKNLQe3Y7sNlClP6njWisjbqOOOtD_aFEUO2z3u2cdPPKD1LtHxuI7Eozp4UE-ySWotTo97R0Tyl4wFKcLy8NDsYN-1EAcdrqzpUcbTxYsETlcfLkckebHra8bmXWVc49ZFbPwUas7UHaQv9sH7zx_EIePytxRfhu9lLaE1qajXxDQh9Gn8RWMLy9H5-Oz-YjaLnrYDcIVp8un1I7HV7PRdA6uvill6BUOWtvjNuwmJo3a7QiIvVoY7VH7o6XUXGUFHbS6UHm3D_nexiees0uCcBYm4FlOLWIiKwRaW9aSx42FXkTJFBfEjOs84_ma61Bjs4uztP_qNbyE4fT3yfxLVmIpygrWLhrqjsJQ3Nq0BWp61eheeuhD66s1ehW6aaD-gxuyJDz3eeCQRc-b_xka28-Nxn8I-k9hj6G1XS_iTDpTtD1uGr0RvYmANPSvgJcC_2rD3yN0oTULm1JQf4X325Vraezty7DQBL8-WrPinC7MHVQW14_ivRtRTNPsB433TUqAsRB0PtyHti7Ywh9Y3-T9z53Y-1nlPNDzIMv2p-Sjp-rpYL0Lxx8pk8nzv6KVy81B8p_2QGo4_8CYPremgsrKtSOzTL5xDjeZ95tM1N4J1JST802Fd1Z6tFEpTDFsGc9gJowllyTtZGVlngy8rbGdlGhLTp_Jd5b4AmkNGrAkxyWvlWdJmyUqLDkDlgjFnZOCJT-SdlJx_Ycx5VaPNfWqSAZLrhz--D_Jygnq" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

## 2. Detailed Sequence Flows

### A. SSH Login & Session Initialization

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNp9VX9v2zgM_SqEMXQJEMdNd0Axo8ktbXxYgaTrJe12uLYIFIuJjcqSJ8lpg2H32Y-y8nMNlj8sWeEjqcdH-keQKo5BHBj8XqFMcZCzhWbFowT6sdQqDbeCrVD7k5Jpm6d5yaSFyeTzAJgBYzIOjVulLZydNd_a3fZHzswtJyDyIrcGGh9PQ86wULKdKjk_grpkJnOwem1EaNNoRludQtiD-nXBCoza_vCIg6Fi3DkQtE4FLlFAY3J_PYA_zjudI_b3NhfGARZo1_bRbj-VFO33DgaXDh0tmfap8Vm9tvmMcH8Pc4vwrT8koId6WsNez_EYOxbhoqzPep8uMmVsD8KSGD078_bOjKyJxhj6lc1QUmRGTktmzIvSnNhNM0yf4ZMLCwV7FWqRS9PtrAP2R-E23ASNyZUEKra0yFugMSUfyCGXEOlKRpUtyoPIrhIELNmLJCOLmuSRLxHqKGAyFMLbO8Ot_X7lOFpMqfoLraoS3rs037tyGlXpFN9W9Yi7RM6VszVqbqOM0a0rLyl3A6ME5XM_Scbdd42cQ1jJ5oEPz3lccw8zpSxsdN-C_uTq-tpdRjlflUBa7rRaQakVnVb4S9l8PrcUlVQjV_CMK2gYy4mLuaiIDg7LnMELy-2U_mseucwELWXNuJJiBXejL_d33Y-np66OApkkioxlAmFYi7HzAZzY5sS6OfDlhE48q9J68ma5jLyQoj3tPwbvHDGPgcc60Bb7FXU-X5H7xfKh8wTdrtN9-VLlvEEbtzSbB7DBJSWfDJOrO6i9tyBVRSmovBz-Gn8ZOc4WNTPfPifjBCqD2jVQ98_1YBF2D0Hx1hLdC7EpFb5iKhpHb-fepxs36wRRGISNMF1qbxzv5T7q_9OojZo-63pv3iA8SdqsJA0fLUo7gDDk6KLSRqpQ5PLZ0BZfU1Fx7GZuZu1S9m79chNBlCk6rItxPFKaKWqxcFwrOXaPPQycuDYvFIfTc9LKb5xtxa6pW-cMo8lVcpOs6ZL8QEv1EIxhOtU4p_pla_F0XJfu5uLJL3PRu6ixa4LHpOqtCNoblCeivYMMLsNd0I3V7u-DZumXJXWJ74VzGs2djnt8gEwpIp9IYTT9YJh8TYbTYf8yGe752GNjTFdG-qhNOjHQEB3UHyF4cAp9gofrC7EUPYjh4oay6D3Bf3TzoBUsdM6D2OoKW0GBumDu9UdADgr39eQ4Z5WwZCgoGzpIBQ3lPA1-tgL6NvyrVLFB0-hbZEE8ZyTUn_8D2o5pZQ" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### B. Key Submission (`unlock` -> `check_and_advance` -> `load_level`)

The `unlock()` Bash function in `/etc/game/.bashrc` wraps `/usr/local/bin/unlock` (symlink to `/opt/game/bin/player/unlock`, mode `111`). `unlock` itself is **not** SUID; it isolates privilege inside two SUID-root child processes (`check_and_advance` and `load_level`).

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNqNVv9v4jYU_1feomlKdKFA73onsYOphbRFBwUBXdetU-QmBqwmcWY7tOh0__ue7QQohW75Jbbzvn7e5z3nuxPxmDotR9J_CppFtMfIQpD0IQN8SKS4gHFC1lTYk5wIxSKWk0zBdEmTBIiECyKXUGQJj55cD54FyfND8rdGQitYWXCbzaYPGc9q09t-z3ur0V1SqxDpRUiyOCTximCY4GoV-PSl2TygN-Ak1moJvsOErmjyvnzvQkvXV0TUFySl9fjRvE_ix4fMSlsMap2OSbpVZmC_mSP8ZPNrQb2Qoo5LktQfWVbfFbUiO7KSLTKSuNP-1bg_DnzARdi_uvF-BUElT1YU3yQBHfuKEVhQVbDY9fas2eha8OAEmaICvtG13uyFXvn8KovHlClFY3ii6w64X9twenaGIBMhfVCCpSmN932YWrQgZznFIn-AORdPZhEX-ak7nfX6N3pHX2iUuG_q5UMhqThi81kwRUOSJC7GgzYwcsTd8UzK2qEPUcIlNWsrDTSLrTFjY2vrdyrYfA1ELFZ_Nf-Gdltjlj9r1CrwENyIp3mBVqbX57XTs8_ar_faXO-iBRfBVf8G-sNh0Oufz4K3AtNgEHRnYBjmg4y4wFAXZEWL3Dc-EqpRvpyMhpALvsCaSri7DiaBgSNDjrV_K1stUTsaGHbTnu-7nIwGg4vz7rf9rzv1pS9MwcetQAn3K550eYZtroqEKMYz-RPc8wKWGDkGgoyL1zvBqCUF0w4Vo2iCtcDZwFDc5H441BKdpZ4OBgIjWwFgNlX2BwrZndyPZ6MwpWmU5i7LtBnfdINdff7kbXU1esZPymRKVLTcfvpvAI-DePpa6BCQdwKR1H1UgbMByMbzfjD9eUkXXfHGBjLDpOOYQa1Tinxo27PQbI_7Ke0Oz_9wjbz3yjia21Q7nCdkAW1wM_pcjs4OZvFi195xF7fjHvbIlubTYFbFW7aGXmz86I1Nvd3wISFShUUeE_3l5OTkHcRupsFkhq_ZCMwck1ITGNyqofyqHd_0IY42ltJ3UuiOhsP-7P8Qo3GQGJ2Ovnha29Foh-H2FrJT0EfaNHG8vbahVcs4LimSBko4toi6pY1NQnsW3hshe14q_toAdXOHlaan6RALnqNjtjLk4PFaSroOlVqHUaFkRDOqzy8Z3l0woTkX6rUr0wAZfVG2GOV1SeOjAe2QNMVcyYLKHYpicHiv4UW92wYWDqhB0ztidifRsWCongu6YryQZVRlysifyim498FgMLrzjgZqKyzkOot2E1QUTWG5TC8t-XMGtYldpzyGL42G3uQmiGk3uAn24Mp2kNlsNovqB6P893gsWKJYBlEMtRpy6efr0TCoxs-ebBgKOkf2LKvfoCawOUiFo1-22w1bqIYHv6CkJVyIfEtz5fjOQrDYaSlRUN9JqUiJ3n538DpI9R9jTOekSLRgwvkTHkTYxZJFzg_fwb-qPzlPK23Bi8XSac0JevvxL0k1Ntw" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### C. Level Reload (`reload` -> `reload_level` -> `load_level`)

Players can reset a broken or modified workspace back to its clean template via `reload`:

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNqdVO9r2zAQ_VcOM4bD4rmmg4Kh-bCmbIPsBwn7snUYRb7EorKknaSkpfR_n2Qla5qFMeZPp9N7unvvJD9kXLeY1ZnFnx4Vx6lga2L9jYLwMe40wRfJ7pFSxjByggvDlINFh1ICs_CW2Q4IpWZtPoItMWNO4ecDIhISFvKqqsagtCoWXz9MR38y3qGbbYYSa3SNxA1KyCMW3lxU1QnCrDqP6BIdL9esx3LgVOeNRWuFVq9td4K06yr2dKpIYiQXislkkF3vNKS9IRW2ksIaSm-plJozWS6FKg-hCXKAnaPVcoPhPCYhVt0IFuV6EcwsQ2C2Q3hET9bUYITBYPorWGm6HQK8Qy7z34btiAlfHBS-8kQY5CfFyvfL_dC02WcvL6E6T8ln1YPPNSzj2P9mNRQFl8iUN09HBOaev3DagHAd46zZMse7MQxw6BgttSfgpBW8hNL1BqxjDtMxqI69nA2CnjmwyZ_GOYbv3iL92FkxOySRvVccCpLGTUO_LUp0GAKlCynUrQ0h3nHpW7zsot5iArzTWwXFPMW9buHi7CwuFlfXn67_1cL9GHjXCsrff_54PYKckOsNEqxI95B6aYFv29H_z-AmexEPv8mOzNvf2d11XnohnVDA26D4mHSEbRrCFaHtdq_lLAypabxpw4gaE1o3LhtnaxJtVjvyOM56pJ7F5UPmOuzjD6fFFfMyAqXWtyHBJQtN8-xxnIVn-U3rfs8m7dddVq-YtPj4CxXoguQ" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

### D. Final Hint Request (`giveup`)

`/usr/local/bin/giveup` (symlink to `/opt/game/bin/player/giveup`, SUID `4711`) reveals the current level's final hint at the cost of earning `0` points for that level:

<iframe src="https://mermaid.live/embed?theme=default&look=classic&mode=light#pako:eNp9U2Fv2jAQ_SsnfwIpI0WaNAmJVtCkXbQCFVBN3ZiQiY_EWmJntgNCVf_7LhhGO8b85c7n87vze-cXlmqBrMcs_qpRpRhJnhleLhTQ4qnTBh4LvkPjIxU3Tqay4srBvdxgXQG3kHmvNXtKIvj4qdttn2dHwyYz3HATZrzEUKz2tiNWC-WzfZ0P19ceuHeA9Yc-9uYwEaicXO_AIC-gtmhgIzlk6GopWu2QnGq7d98BEIKv04MFGxiEna7B1gdn23TqNJhagculvYHWLlTtJvdCjwu2WzAIyT6TbalwDESZVBteSAF8pY2zsJUu1_WegzTnKkPb_utV0bAHw_g-GUMyGsVRMpjH_8i4Q5fmUOAGiwBSXVYFOhSBj4AiOgPgSvj9MtXKEUedtVS8WOZSuYOqhTtdhn4fuj5-Vm46eXgYDm6_nB2_I_F7Mr6b_IBnoi_nGyR4UkTs3pRwOcJe6yOLWFhshovQfK8XGnh6jIgIqIzODFoLs3hOQE1Cv0uv5tYt60pwqtHvdDrw9XM8jfej0FDRv7mAmoxn8XROZj4h5VeltFZqZaF1vBkcKT7V-vOY_lUATpbYvgB-OxmNkvn_GIukrciFB18jsQVJFsBJJa_hgl1BpWlrYU0T1UzjgasjiUqwgGVGCtZzpsaAlWhK3mxfGFFeNt9a4JrXhaPEQuufFEiJNStT9how-pbftC6Pt42us5z11pzEef0NuRJSJg" width="100%" height="480" style="border:0" loading="lazy" title="Mermaid diagram" sandbox="allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox"></iframe>

---

## 3. Level-Specific Runtime Environments

`__sync_level_env` in `/etc/game/.bashrc` dynamically adapts the player's shell environment based on the active level:

| Level | Condition | Runtime Behavior |
|---|---|---|
| **Level 7 (`Underworld`)** | `lvl == 7` | Exports `VAR_1=122` and `VAR_2=103` in the player's shell environment; unset on all other levels. |
| **Level 11 (`Thrinacia`)** | `lvl == 11` | Enables **Mirror World** (`__enable_level11_mirror`): normal commands (`ls`, `cd`, `cat`, `grep`, etc.) trigger humorous trap messages via `__mirror_trap`, while reversed command aliases (`sl`, `dc`, `tac`, `perg`, etc.) execute the real utilities. Cleared by `__disable_level11_mirror` upon leaving Level 11. |
| **Level 13 (`Ithaca`)** | `lvl == 13` and `level_loaded == 1` | Runs `/etc/game/level13_session.sh "$HOME"`, which initializes `royal_harbour/watch_post/tide_ledger.txt` via `harbour_keeper --init`, installs a per-minute player cron job (`* * * * * harbour_keeper`), and launches `ithaca_watch` in the background (`setsid`). Cleaned up automatically on reload, login before load, or leaving Level 13. |

---

## 4. Privilege & Database Interaction Summary

Every database-touching action flows through root-owned SUID binaries (`4711`) using `game/lib/db.c` (SQLite `WAL` mode, `5000 ms` busy timeout, `PRAGMA foreign_keys=ON`):

| Component | Mode | Caller Validation | SQLite Tables Read / Written |
|---|---|---|---|
| `unlock` | `111` (Non-SUID) | `getuid()` / `getpwuid()` | None directly (delegates via pipe/fork to `check_and_advance` & `load_level`) |
| `check_and_advance` | `4711` (SUID `root`) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress`, `levels`; writes `progress`, `submissions` inside `BEGIN IMMEDIATE` |
| `load_level` | `4711` (SUID `root`) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress`, `levels`, `level_content` |
| `reload` (`reload_level.c`) | `111` (Non-SUID) | `getuid()` / `getpwuid()` | None directly (queries `get_level` and executes `load_level`) |
| `giveup` | `4711` (SUID `root`) | `getuid()` / `getpwuid()` | Reads `progress`, `levels`, `level_content`; writes `progress`, `submissions` inside `BEGIN IMMEDIATE` |
| `game_complete` | `111` (runs under `load_level` SUID) | `argv[1]` must match `getpwuid(getuid())` | Reads `progress`; drops privileges (`setgid`/`setuid`) before running `odyssey_tty_cutscene` |
| `get_level` | `4711` (SUID `root`) | `getuid()` / `getpwuid()` | Reads `progress` |
| `get_level_name` | `4711` (SUID `root`) | `getlogin()` / `$USER` | Reads `progress`, `levels` |
| `instructions` | `755` (Non-SUID) | None | None (static stdout presentation) |

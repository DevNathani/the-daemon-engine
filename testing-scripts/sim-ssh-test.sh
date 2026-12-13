sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p3@127.0.0.1 'sleep 30' &
sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p3@127.0.0.1 'sleep 30' &

sleep 3

sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p4@127.0.0.1 'sleep 30' &
sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p4@127.0.0.1 'sleep 30' &


sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 player5@127.0.0.1 'sleep 30' &
sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p5@127.0.0.1 'sleep 30' &

sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p6@127.0.0.1 'sleep 30' &
sshpass -p 'test' ssh -tt \
  -o StrictHostKeyChecking=no \
  -p 2222 p6@127.0.0.1 'sleep 30' &


sudo docker exec game-server bash -c \
  "utmpdump /run/utmp | grep USER_PROCESS"

sudo docker exec game-server bash -c \
  "ps -eo pid,ppid,user,tty,args | grep '[s]shd'"

wait

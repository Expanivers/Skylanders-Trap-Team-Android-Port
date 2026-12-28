# On the phone (adb shell sh power.sh SECONDS): battery current, clocks, GPU load, and CPU time by thread of the running game
n=${1:-30}; p=$(pidof org.trapport.trapteam); g=/sys/class/kgsl/kgsl-3d0
[ -z "$p" ] && echo "game not running" && exit 1
snap() { for t in /proc/$p/task/*; do c=$(cat $t/comm 2>/dev/null); s=$(sed 's/.*) //' $t/stat 2>/dev/null | cut -d' ' -f12,13,37); echo "${t##*/} $s $c"; done; }
snap > /data/local/tmp/a.txt; t0=$(cut -d' ' -f1 /proc/uptime | tr -d .)
q0=$(cmd battery get -f counter); i=0; while [ $i -lt $n ]; do
  echo "S $(cmd battery get -f current_now 2>/dev/null) $(cat $g/gpu_busy_percentage | tr -d ' %') $(cat $g/gpuclk 2>/dev/null || cat $g/clock_mhz 2>/dev/null) $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq) $(cat /sys/devices/system/cpu/cpu6/cpufreq/scaling_cur_freq)"
  i=$((i+2)); sleep 2; done
t1=$(cut -d' ' -f1 /proc/uptime | tr -d .); snap > /data/local/tmp/b.txt; echo "T $(( (t1-t0)*10 )) $q0 $(cmd battery get -f counter)"
awk 'NR==FNR{a[$1]=$2+$3;next} {d=$2+$3-a[$1]; if(d>5) {n=$5; for(k=6;k<=NF;k++) n=n" "$k; print "C",d,$4,$1,n}}' /data/local/tmp/a.txt /data/local/tmp/b.txt | sort -k2 -nr | head -24
dumpsys battery | grep -m1 ' temperature'

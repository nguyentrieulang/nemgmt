#!/bin/bash
# Runs the cmdline app against the demo server as real processes (LLD docs/LLD-api-cmdline.md,
# cases 50-59): make -C tests app-run [CFG=plain|asan|tsan], or
#   bash cmdline_run.sh <server binary> <cmdline binary>
# It uses the fixed ports 3388, 3400 and 3401. When another program holds them (a server that is
# running), run it in a network namespace of its own:
#   unshare -rn sh -c 'ip link set lo up && exec bash cmdline_run.sh "$0" "$1"' <server> <cmdline>

SERVER=$1
CMDLINE=$2
[ -x "$SERVER" ] && [ -x "$CMDLINE" ] || { echo "usage: $0 <server> <cmdline>"; exit 2; }

if ss -Hlun 'sport = :3388 or sport = :3400 or sport = :3401' | grep -q .; then
	echo "cmdline-run: UDP port 3388, 3400 or 3401 is in use (see the top of this script)"
	exit 2
fi

D=$(mktemp -d /tmp/cctest-cmd-XXXXXX) || exit 2
PIDS=()
cleanup() {
	for p in "${PIDS[@]}"; do kill -9 "$p" 2>/dev/null; done
	rm -rf "${D:?}"
}
trap cleanup EXIT
# An app that ended early must fail its checks, not end this script through the pipe to fd 7.
trap '' PIPE

LOG='[log]\nenabled = true\nlevel = error\nto_stdout = true\nto_file = false\n'
{
	printf "$LOG"
	printf '[performance]\nenabled = true\ninterval_s = 1\n[peer]\nfw_version = 4.5.6\nheartbeat_period_s = 3\n'
} > "$D/server.base"
{ printf "$LOG"; printf '[peer]\nheartbeat_period_s = 3\n'; } > "$D/cmd.base"
head -c 65536 /dev/urandom > "$D/fw.img"

failed=0
passed=0
CASE=
bad=0
RC=
begin() {
	CASE=$1
	bad=0
	cp "$D/server.base" "$D/server.ini"
	cp "$D/cmd.base" "$D/cmd.ini"
}
check() { # description, command...
	local what=$1
	shift
	"$@" && return 0
	echo "  check failed: $what"
	bad=1
}
end() {
	exec 7>&-
	if [ $bad = 0 ]; then
		echo "[ OK ] $CASE"
		passed=$((passed + 1))
	else
		echo "[FAIL] $CASE"
		for f in "$D"/*.out; do echo "  --- ${f##*/}"; tail -n 25 "$f"; done
		failed=$((failed + 1))
	fi
	for p in "${PIDS[@]}"; do kill -9 "$p" 2>/dev/null; done
	PIDS=()
	rm -f "${D:?}"/*.out "${D:?}/in"
}

waitFor() { # file, text, tenths
	for ((i = 0; i < $3; i++)); do
		grep -qF -- "$2" "$1" 2>/dev/null && return 0
		sleep 0.1
	done
	return 1
}
finish() { # pid, [tenths of a second, default 200]; sets RC ("hang" when it had to be killed)
	for ((i = 0; i < ${2:-200}; i++)); do
		if ! kill -0 "$1" 2>/dev/null; then
			wait "$1"
			RC=$?
			return
		fi
		sleep 0.1
	done
	kill -9 "$1" 2>/dev/null
	wait "$1" 2>/dev/null
	RC=hang
}
exitedWith() { [ "$RC" = "$1" ] || { echo "  exit code $RC"; return 1; }; }
clean() { ! grep -qE 'ERROR: (Address|Leak)Sanitizer|WARNING: ThreadSanitizer|runtime error:|terminate called' "$@"; }
has() { grep -qF -- "$2" "$1"; }
hasNot() { ! grep -qF -- "$2" "$1"; }

startServer() { # [listen address]
	"$SERVER" "$D/server.ini" > "$D/server.out" 2>&1 &
	SPID=$!
	PIDS+=($SPID)
	waitFor "$D/server.out" "listening on UDP ${1:-127.0.0.1}:3388" 200
}
stopServer() {
	kill -INT $SPID 2>/dev/null
	finish $SPID
	check "server exit code 0" exitedWith 0
}
# Device requests the server answered, one "reply" line each (read after it stopped, so that its
# output is complete). Device info and performance are not device requests.
requests() { grep -c '^\[server\] reply ' "$D/server.out"; }

# The app with the given input, to its end.
runCmd() { # output file, input (printf format), arguments...
	local out=$1 input=$2
	shift 2
	# shellcheck disable=SC2059
	printf "$input" | "$CMDLINE" "$@" > "$out" 2>&1 &
	local pid=$!
	PIDS+=($pid)
	finish $pid 400
}
# The app reading from a pipe that stays open (fd 7).
startCmd() { # output file, arguments...
	local out=$1
	shift
	mkfifo "$D/in"
	"$CMDLINE" "$@" < "$D/in" > "$out" 2>&1 &
	CPID=$!
	PIDS+=($CPID)
	exec 7> "$D/in"
}

# 50
begin cmdline_basic_commands
check "server is listening" startServer
startCmd "$D/c.out" -c "$D/cmd.ini"
check "local address is printed" waitFor "$D/c.out" "[cmdline] local 127.0.0.1:3400" 100
check "server address is printed" waitFor "$D/c.out" "[cmdline] server 127.0.0.1:3388" 50
check "loopback is warned about with -c" waitFor "$D/c.out" "[cmdline] warning: server address is loopback; check [network] in $D/cmd.ini" 50
printf '2\n1\n3\n1\n2\n0\n2\n0\n' >&7        # GPIO: set 3, back
check "set GPIO is ok" waitFor "$D/c.out" "[cmdline] result setGpio: ok" 100
printf '3\n2\n0\n' >&7                        # chip read: RDAC
check "RDAC: no hardware" waitFor "$D/c.out" "[cmdline] result readRdac: device fail" 100
printf '1\n4\n3\n0\n' >&7                     # connection: device info, online
check "device info" waitFor "$D/c.out" "[cmdline] device info: fwVersion 4.5.6" 100
check "online is asked" waitFor "$D/c.out" "[cmdline] online: " 100
sleep 1.5                                     # the first performance sample
printf '5\n1\n0\n0\n' >&7
check "performance" waitFor "$D/c.out" "[cmdline] perf: cpu " 100
finish $CPID
check "exit code 0" exitedWith 0
check "says bye" has "$D/c.out" "[cmdline] bye"
stopServer
check "the server saw two device requests" [ "$(requests)" = 2 ]
check "no sanitizer report" clean "$D/c.out" "$D/server.out"
end

# 51
begin cmdline_two_lines_one_write
check "server is listening" startServer
startCmd "$D/c.out"
printf '1\n4\n' >&7                           # one write, the pipe stays open
check "both lines are used" waitFor "$D/c.out" "[cmdline] device info: fwVersion 4.5.6" 100
check "the app is still there" kill -0 $CPID
check "no ini file: says where the server is" has "$D/c.out" "[cmdline] no ini file, server is this machine; use -c or -s"
exec 7>&-
finish $CPID
check "exit code 0" exitedWith 0
stopServer
check "no sanitizer report" clean "$D/c.out" "$D/server.out"
end

# 52
begin cmdline_long_line_and_eof
check "server is listening" startServer
LONG=$(head -c 5000 /dev/zero | tr '\0' 1)
runCmd "$D/long.out" "$LONG\n7\n1\nyes\n"
check "a long line: exit 1" exitedWith 1
check "it says so" has "$D/long.out" "[cmdline] line too long, ignored"
runCmd "$D/menu.out" "2\n"
check "end of input at a menu: exit 0" exitedWith 0
runCmd "$D/mid.out" "2\n1\n5\n1\n"
check "end of input inside a command: exit 1" exitedWith 1
check "it says so (command)" has "$D/mid.out" "[cmdline] end of input inside a command"
runCmd "$D/partial.out" "7\n1\nyes"           # the answer has no end of line
check "an unfinished line is not used: exit 1" exitedWith 1
check "no reset result" hasNot "$D/partial.out" "result resetSystem"
stopServer
check "the server got no request" [ "$(requests)" = 0 ]
check "no sanitizer report" clean "$D"/*.out
end

# 53
begin cmdline_bad_numbers
check "server is listening" startServer
n=0
for value in 261 -1 '' abc 0x '1 2'; do
	n=$((n + 1))
	runCmd "$D/bad$n.out" "2\n1\n$value\n1\n1\n0\n2\n7\n1\nyes\n"
	check "'$value': exit 1" exitedWith 1
	check "'$value': invalid input" has "$D/bad$n.out" "[cmdline] invalid input: index must be a number from 0 to 255"
done
runCmd "$D/nul.out" "2\n1\n5\000x\n1\n1\n0\n2\n"
check "NUL byte: exit 1" exitedWith 1
check "NUL byte: invalid input" has "$D/nul.out" "[cmdline] invalid input: the line contains a NUL byte"
runCmd "$D/key.out" "9\n7\n1\nyes\n"
check "unknown menu key: exit 1" exitedWith 1
# In range for the type, refused by the API: the app goes on.
runCmd "$D/api.out" "2\n1\n100\n1\n1\n0\n2\n0\n0\n"
check "refused by the API: exit 0" exitedWith 0
check "the error is printed" has "$D/api.out" "[cmdline] error setGpio: invalid argument"
stopServer
check "the server got no request" [ "$(requests)" = 0 ]
check "no sanitizer report" clean "$D"/*.out
end

# B2: from a pipe, no command may follow a server that could not be opened
begin cmdline_open_failed_from_pipe
check "server is listening" startServer
runCmd "$D/c.out" "1\n1\nnot-an-ip\n\n0\n2\n1\n7\n1\n1\n0\n2\n"
check "exit code 1" exitedWith 1
check "the open is refused" has "$D/c.out" "[cmdline] error openPeer: "
check "no server" has "$D/c.out" "[cmdline] no server open"
stopServer
check "the server got no request" [ "$(requests)" = 0 ]
check "no sanitizer report" clean "$D"/*.out
end

# Every device command of the menu once (15), fewer than the 20 requests a second the server prints.
# The questions are answered "yes"; the server answers the reset at once.
begin cmdline_all_device_commands
check "server is listening" startServer
input='2\n1\n3\n1\n2\n0\n2\n2\nyes\n3\n4\nyes\n5\n6\n1\n7\n1\n2\n3\n8\n1\n2\n0\n'   # GPIO 1-8
input+='3\n1\n2\n3\n0\n'                                          # chip read 1-3
input+='4\n1\n100\n2\n0\n0\n0\n100\n3\n0\n0\n0\n0\n'                  # RF / DAC 1-3
input+='7\n1\nyes\n0\n0\n'                                          # system reset, quit
runCmd "$D/c.out" "$input"
check "exit code 0" exitedWith 0
for name in setGpio saveGpio readGpio clearGpio reloadGpio manualTestGpio manualGpioMask setGpioCmd \
		readFlashId readRdac readMax2871 setDacFreq setDac61416 setAdl4355 resetSystem; do
	check "one result of $name" [ "$(grep -cF "[cmdline] result $name: " "$D/c.out")" = 1 ]
done
check "15 results" [ "$(grep -cF '[cmdline] result ' "$D/c.out")" = 15 ]
stopServer
check "the server answered 15 requests" [ "$(requests)" = 15 ]
check "no sanitizer report" clean "$D/c.out" "$D/server.out"
end

# 54
begin cmdline_confirm
check "server is listening" startServer
runCmd "$D/no.out" "7\n1\nno\n0\n0\n"
check "exit code 0" exitedWith 0
check "it asks" has "$D/no.out" "Send resetSystem to 127.0.0.1:3388? type yes: "
check "not sent" has "$D/no.out" "[cmdline] not sent"
runCmd "$D/yes.out" "7\n1\nyes\n0\n0\n"
check "exit code 0 (yes)" exitedWith 0
check "sent" has "$D/yes.out" "[cmdline] result resetSystem: "
stopServer
check "the server got exactly one request" [ "$(requests)" = 1 ]
check "no sanitizer report" clean "$D"/*.out
end

# 55
begin cmdline_sigint_while_waiting
startCmd "$D/c.out"                           # no server: the reset waits 15 s
printf '7\n1\nyes\n' >&7
check "the question is asked" waitFor "$D/c.out" "type yes: " 100
sleep 0.5
kill -INT $CPID
finish $CPID 30
check "exit code 130 within 3 s" exitedWith 130
check "it says so" has "$D/c.out" "[cmdline] interrupted"
check "the reset may have run" has "$D/c.out" "[cmdline] the command may already have run on the server"
check "says bye" has "$D/c.out" "[cmdline] bye"
check "no sanitizer report" clean "$D/c.out"
end

# 56
begin cmdline_args_beat_ini
printf '[network]\nlocal_port = 3405\nserver_ip = 127.0.0.9\nserver_port = 4000\n' >> "$D/cmd.ini"
check "server is listening" startServer
runCmd "$D/c.out" "1\n4\n0\n0\n" -c "$D/cmd.ini" -s 127.0.0.1:3388 -l 127.0.0.1:3401
check "exit code 0" exitedWith 0
check "-l wins" has "$D/c.out" "[cmdline] local 127.0.0.1:3401"
check "-s wins" has "$D/c.out" "[cmdline] server 127.0.0.1:3388"
check "a typed address is not warned about" hasNot "$D/c.out" "server address is loopback"
check "the command is answered" has "$D/c.out" "[cmdline] result getDeviceInfo: ok"
runCmd "$D/usage.out" "" -s 127.0.0.1:70000
check "bad port: exit 1" exitedWith 1
check "usage" has "$D/usage.out" "usage: "
runCmd "$D/usage2.out" "" -x y
check "unknown option: exit 1" exitedWith 1
runCmd "$D/usage3.out" "" -s
check "missing value: exit 1" exitedWith 1
stopServer
check "no sanitizer report" clean "$D"/*.out
end

# 57
begin cmdline_config_error
runCmd "$D/c.out" "" -s 192.0.2.1
check "exit code 1" exitedWith 1
check "it says what to set" has "$D/c.out" "set local_ip in [network]"
runCmd "$D/no_ini.out" "" -c "$D/no-such.ini"
check "missing ini: exit 1" exitedWith 1
check "init refuses" has "$D/no_ini.out" "[cmdline] error init: configuration error"
check "no sanitizer report" clean "$D"/*.out
end

# 58
begin cmdline_firmware
rm -rf "${D:?}/store"
mkdir -m 700 "$D/store"
printf '[fwupdate]\ndir = %s\nversion = 1.0.0\n' "$D/store" >> "$D/server.ini"
check "server is listening" startServer
check "firmware update is on" has "$D/server.out" "[server] firmware update: ON, version 1.0.0"
startCmd "$D/c.out"
check "started" waitFor "$D/c.out" "[cmdline] server 127.0.0.1:3388" 100
sleep 1                                       # the server notifies the clients whose heartbeat it got
printf '6\n1\n%s\n1.1.0\nyes\n' "$D/fw.img" >&7
check "success" waitFor "$D/c.out" "[cmdline] firmware result: success (target 1.1.0, server 1.1.0, step verify" 600
check "notify" waitFor "$D/c.out" "[cmdline] firmware notify: status 0, version 1.1.0" 100
exec 7>&-
finish $CPID
check "exit code 0" exitedWith 0
check "stored image is the one sent" cmp "$D/fw.img" "$D/store/current.img"
stopServer
check "no sanitizer report" clean "$D/c.out" "$D/server.out"
end

# 59
begin cmdline_net_two_ips
printf '[network]\nlocal_ip = 127.0.0.2\nallowed_clients = 127.0.0.3\n' >> "$D/server.ini"
printf '[network]\nlocal_ip = 127.0.0.3\nserver_ip = 127.0.0.2\n' >> "$D/cmd.ini"
check "server is listening" startServer 127.0.0.2
runCmd "$D/c.out" "1\n4\n0\n2\n1\n1\n1\n1\n0\n2\n0\n0\n" -c "$D/cmd.ini"
check "exit code 0" exitedWith 0
check "local address" has "$D/c.out" "[cmdline] local 127.0.0.3:3400"
check "server address" has "$D/c.out" "[cmdline] server 127.0.0.2:3388"
check "a read" has "$D/c.out" "[cmdline] device info: fwVersion 4.5.6"
check "a write" has "$D/c.out" "[cmdline] result setGpio: ok"
stopServer
check "nothing was dropped" hasNot "$D/server.out" "source not allowed"
check "no sanitizer report" clean "$D/c.out" "$D/server.out"
end

echo "cmdline-run: $passed passed, $failed failed"
[ $failed = 0 ]

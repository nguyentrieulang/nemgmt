#!/bin/bash
# Runs the two demo apps as real processes: make -C tests app-run [CFG=plain|asan|tsan]
# Usage: app_run.sh <server binary> <client binary>
# The apps use the fixed UDP ports 3388 and 3399 (on 127.0.0.x; a few cases listen on 0.0.0.0
# for a moment), so this is not part of make test and only one run at a time works on a machine.

SERVER=$1
CLIENT=$2
[ -x "$SERVER" ] && [ -x "$CLIENT" ] || { echo "usage: $0 <server> <client>"; exit 2; }

if ss -Hlun 'sport = :3388 or sport = :3399' | grep -q .; then
	echo "app-run: UDP port 3388 or 3399 is in use (another demo or app-run?)"
	exit 2
fi

D=$(mktemp -d /tmp/cctest-app-XXXXXX) || exit 2
PIDS=()
cleanup() {
	for p in "${PIDS[@]}"; do kill -9 "$p" 2>/dev/null; done
	rm -rf "$D"
}
trap cleanup EXIT

cat > "$D/server.ini" <<EOF
[performance]
enabled = true
interval_s = 1
[peer]
fw_version = 4.5.6
EOF
printf '[performance]\nenabled = true\ninterval_s = 1\n' > "$D/client.ini"

failed=0
passed=0
CASE=
bad=0
RC=
begin() { CASE=$1; bad=0; }
check() { # description, command...
	local what=$1
	shift
	"$@" && return 0
	echo "  check failed: $what"
	bad=1
}
end() {
	if [ $bad = 0 ]; then
		echo "[ OK ] $CASE"
		passed=$((passed + 1))
	else
		echo "[FAIL] $CASE"
		for f in "$D"/*.out; do echo "  --- ${f##*/}"; tail -n 15 "$f"; done
		failed=$((failed + 1))
	fi
	for p in "${PIDS[@]}"; do kill -9 "$p" 2>/dev/null; done
	PIDS=()
	rm -f "$D"/*.out
}

# 0 when text shows up in the file within the given number of tenths of a second.
waitFor() { # file, text, tenths
	for ((i = 0; i < $3; i++)); do
		grep -qF -- "$2" "$1" 2>/dev/null && return 0
		sleep 0.1
	done
	return 1
}
# Waits for a process that should end by itself; sets RC ("hang" when it had to be killed).
finish() { # pid, [tenths of a second, default 200]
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
interrupt() { # pid
	kill -INT "$1" 2>/dev/null
	finish "$1"
}
exitedWith() { [ "$RC" = "$1" ] || { echo "  exit code $RC"; return 1; }; }
clean() { ! grep -qE 'ERROR: (Address|Leak)Sanitizer|WARNING: ThreadSanitizer|runtime error:|terminate called' "$@"; }
has() { grep -qF -- "$2" "$1"; }
hasNot() { ! grep -qF -- "$2" "$1"; }

startServer() { # output file
	"$SERVER" "$D/server.ini" > "$1" 2>&1 &
	SPID=$!
	PIDS+=($SPID)
	waitFor "$1" "listening on UDP 127.0.0.1:3388" 200
}
startClient() { # output file, arguments...
	local out=$1
	shift
	"$CLIENT" "$D/client.ini" "$@" > "$out" 2>&1 &
	CPID=$!
	PIDS+=($CPID)
}

# ---- server: normal stop ----
begin app_server_sigint_stops
check "server is listening" startServer "$D/server.out"
check "performance monitoring is on" has "$D/server.out" "[server] performance monitoring: ON, every 1 s"
sleep 1.5
interrupt $SPID
check "exit code 0" exitedWith 0
check "went through the stop path" has "$D/server.out" "stopping ..."
check "no sanitizer report" clean "$D/server.out"
end

# ---- server: the early exit, port already taken ----
begin app_server_port_busy_exits_cleanly
check "first server is listening" startServer "$D/first.out"
FIRST=$SPID
"$SERVER" "$D/server.ini" > "$D/second.out" 2>&1 &
PIDS+=($!)
finish $!
check "second server exits with 1" exitedWith 1
check "performance monitoring was started" has "$D/second.out" "[server] performance monitoring: ON"
check "it says why" has "$D/second.out" "cannot open UDP 127.0.0.1:3388"
check "it did not serve" hasNot "$D/second.out" "listening on UDP"
check "no sanitizer report" clean "$D/second.out"
interrupt $FIRST
check "first server exit code 0" exitedWith 0
end

# ---- client: polls the server ----
begin app_client_prints_perf
check "server is listening" startServer "$D/server.out"
startClient "$D/client.out"
check "client sees the server online" waitFor "$D/client.out" "[client] server is online" 50
check "server says it has no [network] section" has "$D/server.out" "[server] no [network] section, using 127.0.0.1"
waitFor "$D/server.out" " joined" 50   # the server logs the join after the client already sees it online
check "server saw the client join" grep -qE 'PeerMgmt: peer [0-9]+ joined' "$D/server.out"
check "client prints the server version" waitFor "$D/client.out" "[client] server fwVersion 4.5.6" 50
check "a third sample line" waitFor "$D/client.out" "perf #3 " 100
check "it has a RAM figure" grep -qE 'perf #[0-9]+ \(age [0-9]+ s\): cpu .*, ram [0-9]+/[0-9]+ MiB' "$D/client.out"
sleep 1
# interval_s = 1: a handful of lines by now. A period read in the wrong unit prints hundreds.
check "one line a second, not faster" [ "$(grep -c 'perf #' "$D/client.out")" -le 10 ]
interrupt $CPID
check "client exit code 0" exitedWith 0
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/server.out"
end

# ---- firmware update ----
cp "$D/server.ini" "$D/server.ini.base"
cp "$D/client.ini" "$D/client.ini.base"
head -c 65536 /dev/urandom > "$D/fw.img"
head -c 4194304 /dev/urandom > "$D/fw_big.img"
# Log lines are read while the apps run (and one app is killed): without a [log] section stdout is
# fully buffered when redirected, the log backend flushes every line.
logIni() { printf '[log]\nenabled = true\nto_stdout = true\nto_file = false\n'; }
# A fresh store directory and a server.ini that turns the feature on.
fwSetup() { # extra [fwupdate] lines...
	rm -rf "$D/store"
	mkdir -m 700 "$D/store"
	{
		cat "$D/server.ini.base"
		logIni
		printf '[fwupdate]\ndir = %s\nversion = 1.0.0\n' "$D/store"
		[ $# = 0 ] || printf '%s\n' "$@"
	} > "$D/server.ini"
}
clientIni() { # extra [fwupdate] lines...
	{
		cat "$D/client.ini.base"
		logIni
		[ $# = 0 ] || { echo '[fwupdate]'; printf '%s\n' "$@"; }
	} > "$D/client.ini"
}
restarts() { grep -c "restart needed after applying version" "$D/server.out"; }

begin app_fw2_upgrade
fwSetup
clientIni
check "server is listening" startServer "$D/server.out"
check "firmware update is on" has "$D/server.out" "[server] firmware update: ON, version 1.0.0"
started=$(date +%s%3N)
startClient "$D/client.out" --fw "$D/fw_big.img" 1.1.0
finish $CPID 3100                        # beyond the 5 min session
echo "app_fw2_upgrade: client ran $(($(date +%s%3N) - started)) ms"
check "client exit code 0" exitedWith 0
check "client reports success" has "$D/client.out" "[client] firmware result: success"
check "notify arrived" has "$D/client.out" "[client] firmware notify: ok, version 1.1.0"
check "server reached the restart placeholder" waitFor "$D/server.out" "restart needed after applying version 1.1.0" 50
check "stored image is the one sent" cmp "$D/fw_big.img" "$D/store/current.img"
# measured, not asserted: blocks per second reaching the server within the 5 min session
grep -o "fw: image sent, [0-9]* blocks in [0-9]* ms" "$D/client.out" |
	awk '{ print "app_fw2_upgrade: " int($4 * 1000 / ($7 ? $7 : 1)) " blocks/s (" $4 " blocks, " $7 " ms)" }'
startClient "$D/client2.out" --fw "$D/fw.img" 1.1.0
finish $CPID
check "same version: exit code 2" exitedWith 2
check "same version refused" has "$D/client2.out" "[client] firmware result: version invalid"
check "same version explained" has "$D/client2.out" "already runs this version"
check "no second restart" [ "$(restarts)" = 1 ]
check "server is still running" kill -0 $SPID
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/client2.out" "$D/server.out"
end

# ---- firmware update: the client dies in the middle, the session times out ----
begin app_fw2_client_killed_midway
fwSetup "session_timeout_s = 6"
check "server is listening" startServer "$D/server.out"
clientIni "block_size = 16"
startClient "$D/client.out" --fw "$D/fw_big.img" 1.1.0
check "first client opened a session" waitFor "$D/client.out" "fw: session opened" 100
kill -9 $CPID
wait $CPID 2>/dev/null
clientIni "busy_retries = 0"
startClient "$D/client2.out" --fw "$D/fw.img" 1.2.0      # another version: not a repeated open
finish $CPID
check "second client exit code 2" exitedWith 2
check "second client sees a busy server" has "$D/client2.out" "[client] firmware result: server busy"
# only the cleaner thread of the server prints this line
check "the abandoned session times out" waitFor "$D/server.out" "firmware update: session closed, timed out" 200
clientIni
startClient "$D/client3.out" --fw "$D/fw.img" 1.1.0
finish $CPID
check "third client exit code 0" exitedWith 0
check "third client reports success" has "$D/client3.out" "[client] firmware result: success"
check "server reached the restart placeholder" waitFor "$D/server.out" "restart needed after applying version 1.1.0" 50
check "one restart" [ "$(restarts)" = 1 ]
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/client2.out" "$D/client3.out" "$D/server.out"
end
cp "$D/server.ini.base" "$D/server.ini"
cp "$D/client.ini.base" "$D/client.ini"

# ---- [network]: other loopback addresses stand for other boards ----
serverNet() { # [network] lines...
	{ cat "$D/server.ini.base"; logIni; echo '[network]'; printf '%s\n' "$@"; } > "$D/server.ini"
}
clientNet() { # [network] lines...
	{ cat "$D/client.ini.base"; logIni; echo '[network]'; printf '%s\n' "$@"; } > "$D/client.ini"
}
startServerAt() { # output file, listen address
	"$SERVER" "$D/server.ini" > "$1" 2>&1 &
	SPID=$!
	PIDS+=($SPID)
	waitFor "$1" "listening on UDP $2:3388" 200
}
runServer() { # output file: a server that has to end by itself
	"$SERVER" "$D/server.ini" > "$1" 2>&1 &
	PIDS+=($!)
	finish $!
}

begin app_net_allowed_ip_works
serverNet "local_ip = 127.0.0.2" "allowed_clients = 127.0.0.3"
clientNet "local_ip = 127.0.0.3" "server_ip = 127.0.0.2"
check "server is listening" startServerAt "$D/server.out" 127.0.0.2
startClient "$D/client.out"
check "client uses the addresses" waitFor "$D/client.out" "[client] UDP 127.0.0.3:3399 -> server 127.0.0.2:3388" 100
check "client sees the server online" waitFor "$D/client.out" "[client] server is online" 100
check "a command is answered" waitFor "$D/client.out" "[client] SET_GPIO result: ok" 50
check "nothing was dropped" hasNot "$D/server.out" "source not allowed"
interrupt $CPID
check "client exit code 0" exitedWith 0
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/server.out"
end

begin app_net_other_ip_dropped
serverNet "local_ip = 127.0.0.2" "allowed_clients = 127.0.0.3"
clientNet "local_ip = 127.0.0.4" "server_ip = 127.0.0.2"
check "server is listening" startServerAt "$D/server.out" 127.0.0.2
startClient "$D/client.out"
check "the command times out" waitFor "$D/client.out" "[client] SET_GPIO result: timeout" 100
check "server says why" waitFor "$D/server.out" "packet from 127.0.0.4:3399" 50
check "... source not allowed" has "$D/server.out" "dropped, source not allowed"
check "the client is not answered" hasNot "$D/client.out" "server is online"
interrupt $CPID
check "client exit code 0" exitedWith 0
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/server.out"
end

# The client's own source filter: a server on 0.0.0.0 asked at 127.0.0.2 answers from 127.0.0.1,
# which is not the address the client talks to.
begin app_net_client_drops_other_source
serverNet "local_ip = 0.0.0.0" "allowed_clients = 127.0.0.3"
clientNet "local_ip = 127.0.0.3" "server_ip = 127.0.0.2"
check "server is listening" startServerAt "$D/server.out" 0.0.0.0
startClient "$D/client.out"
check "the command times out" waitFor "$D/client.out" "[client] SET_GPIO result: timeout" 100
check "client says why" waitFor "$D/client.out" "dropped, source not allowed" 50
check "the reply came from another address" has "$D/client.out" "packet from 127.0.0.1:3388"
check "the server let the client in" hasNot "$D/server.out" "source not allowed"
interrupt $CPID
check "client exit code 0" exitedWith 0
interrupt $SPID
check "server exit code 0" exitedWith 0
check "no sanitizer report" clean "$D/client.out" "$D/server.out"
end

# The two cases below listen on 0.0.0.0 for a few seconds, with 127.0.0.3 as the only allowed
# client. The EXIT trap above kills a server a failed case leaves behind.
begin app_net_refuses_without_list
serverNet "local_ip = 0.0.0.0"
runServer "$D/server.out"
check "server exits with 1" exitedWith 1
check "it says why" has "$D/server.out" "[server] refusing to start: listening on 0.0.0.0 needs allowed_clients"
check "it did not serve" hasNot "$D/server.out" "listening on UDP"
check "no sanitizer report" clean "$D/server.out"
end

begin app_net_fw_needs_allow
fwSetup
printf '[network]\nlocal_ip = 0.0.0.0\nallowed_clients = 127.0.0.3\n' >> "$D/server.ini"
check "server is listening" startServerAt "$D/server.out" 0.0.0.0
check "firmware is off, with the reason" has "$D/server.out" "[server] firmware update: off (listening on a network address"
check "firmware is not on" hasNot "$D/server.out" "firmware update: ON"
interrupt $SPID
check "server exit code 0" exitedWith 0
fwSetup "allow_network = true"
printf '[network]\nlocal_ip = 0.0.0.0\nallowed_clients = 127.0.0.3\n' >> "$D/server.ini"
check "server is listening again" startServerAt "$D/server2.out" 0.0.0.0
check "firmware is on when allowed" has "$D/server2.out" "[server] firmware update: ON, version 1.0.0"
interrupt $SPID
check "server exit code 0 again" exitedWith 0
check "no sanitizer report" clean "$D/server.out" "$D/server2.out"
end

begin app_net_bad_key_exits
serverNet "server_lp = 127.0.0.1"
clientNet "server_lp = 127.0.0.1"
runServer "$D/server.out"
check "server exits with 1" exitedWith 1
check "server names the key" has "$D/server.out" "server_lp"
check "server did not serve" hasNot "$D/server.out" "listening on UDP"
startClient "$D/client.out"
finish $CPID
check "client exits with 1" exitedWith 1
check "client names the key" has "$D/client.out" "server_lp"
check "no sanitizer report" clean "$D/server.out" "$D/client.out"
end

begin app_net_client_loopback_local
clientNet "server_ip = 192.0.2.1"
startClient "$D/client.out"
finish $CPID
check "client exits with 1" exitedWith 1
check "it says what to set" has "$D/client.out" "set local_ip in [network]"
check "no sanitizer report" clean "$D/client.out"
end

cp "$D/server.ini.base" "$D/server.ini"
cp "$D/client.ini.base" "$D/client.ini"

echo "app-run: $passed passed, $failed failed"
[ $failed = 0 ]

#!/bin/sh
set -eu

app="$PWD/eventy"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cd "$scratch"

expect() {
    if ! grep -Fq "$1" session.log; then
        printf 'FAIL  expected %s\n' "$1" >&2
        cat session.log >&2
        exit 1
    fi
}

"$app" > session.log <<'COMMANDS'
register alex demo
login alex demo
add-balance nan
add-balance inf
add-balance 50
create-event seated Demo 2099-01-01 Hall 10 2 2147483647
create-event seated Demo 2099-01-01 Hall 10 2 3
logout
login admin admin123
approve-request 1
logout
login alex demo
buy-ticket 1 2 B2 A1
buy-ticket 1 2 A2 A1
wallet
show-seating 1
exit
COMMANDS
expect 'Invalid number: nan'
expect 'Invalid number: inf'
expect 'Seating capacity exceeds the supported range.'
expect 'Request approved. Event published.'
expect 'Tickets purchased successfully. Total: 20'
expect 'At least one selected seat is unavailable.'
expect 'Balance: 30'
expect 'A   [X] [ ] [ ]'
expect 'B   [ ] [X] [ ]'
expect 'Data saved. Goodbye.'
echo 'PASS  a rejected group leaves both wallet and inventory unchanged'

"$app" > session.log <<'COMMANDS'
login alex demo
list-tickets
wallet
buy-ticket 1 1 A2
enter-event 1
cancel-event Schedule changed
exit-event
wallet
list-tickets
COMMANDS
expect 'Ticket #1 | Demo | count: 2 | paid: 20 | seats: B2,A1'
expect 'Balance: 30'
expect 'Tickets purchased successfully. Total: 10'
expect 'Event cancelled.'
expect 'Balance: 50'
expect 'You do not have active tickets.'
expect 'Data saved. Goodbye.'
echo 'PASS  reload, reuse a free seat, refund both purchases and save at EOF'

"$app" > session.log <<'COMMANDS'
register sam demo
login sam demo
add-balance 0.30
create-event ticketed Discount 2099-01-01 Hall 0.10 4
create-event ticketed Small 2099-01-01 Hall 0.00000001 10
logout
login admin admin123
approve-request 2
approve-request 3
logout
login sam demo
buy-ticket 2 3
wallet
buy-ticket 2 1
add-balance 0.0000001
buy-ticket 3 1
exit
COMMANDS
expect 'Tickets purchased successfully. Total: 0.3'
expect 'Balance: 0'
expect 'Insufficient balance.'
expect 'Tickets purchased successfully. Total: 1e-08'

"$app" > session.log <<'COMMANDS'
login sam demo
wallet
list-tickets
event-info 3
enter-event 3
cancel-event Refund
exit-event
wallet
exit
COMMANDS
expect 'Balance: 9e-08'
expect 'Small | count: 1 | paid: 1e-08'
expect 'Ticket price: 1e-08'
expect 'Balance: 1e-07'
echo 'PASS  decimal purchases, small prices and refunds survive a restart'

cp data/eventy.db previous.db
touch data/eventy.db.tmp
if "$app" </dev/null >session.log 2>&1; then
    echo 'FAIL  unfinished save was not detected' >&2
    exit 1
fi
expect 'Could not save data'
cmp previous.db data/eventy.db
rm data/eventy.db.tmp
echo 'PASS  a blocked save preserves the previous database'

sed 's/^USER|CLIENT|2|alex|demo|[^|]*|[^|]*|/USER|CLIENT|2|alex|demo|50|invalid|/' previous.db >data/eventy.db
cp data/eventy.db damaged.db
if "$app" </dev/null >session.log 2>&1; then
    echo 'FAIL  invalid stored identifiers were silently discarded' >&2
    exit 1
fi
expect 'Invalid stored identifier list.'
cmp damaged.db data/eventy.db
echo 'PASS  invalid identifiers stop loading without rewriting the file'
cp previous.db data/eventy.db
echo 'INVALID' >>data/eventy.db
cp data/eventy.db damaged.db
if "$app" </dev/null >session.log 2>&1; then
    echo 'FAIL  malformed database was accepted' >&2
    exit 1
fi
expect 'Could not load data/eventy.db'
cmp damaged.db data/eventy.db
echo 'PASS  a malformed record causes a clean stop without overwriting data'

# A stale counter used to let two clients receive the same ID after a restart.
reject_snapshot() {
    cat >data/eventy.db
    cp data/eventy.db damaged.db
    if "$app" </dev/null >session.log 2>&1; then
        printf 'FAIL  accepted snapshot with %s\n' "$1" >&2
        exit 1
    fi
    expect "$2"
    cmp damaged.db data/eventy.db
}
reject_snapshot 'stale next ID' 'Duplicate or inconsistent stored identities.' <<'DB'
USER|CLIENT|2|alex|demo|0|||
META|2|1|1|1|1
DB
reject_snapshot 'duplicate user ID' 'Duplicate or inconsistent stored identities.' <<'DB'
META|4|1|1|1|1
USER|CLIENT|2|alex|demo|0|||
USER|CLIENT|2|sam|demo|0|||
DB
reject_snapshot 'duplicate user name' 'Duplicate or inconsistent stored identities.' <<'DB'
META|4|1|1|1|1
USER|CLIENT|2|alex|demo|0|||
USER|CLIENT|3|alex|demo|0|||
DB
reject_snapshot 'exhausted counter' 'Stored identifier counter exhausted.' <<'DB'
META|2147483647|1|1|1|1
DB
reject_snapshot 'malformed notification' 'Invalid notification read flag.' <<'DB'
META|3|1|1|1|2
USER|CLIENT|2|alex|demo|0|||
NOTIFICATION|2|1|2026-01-01|maybe|Test
DB
echo 'PASS  duplicate identities, invalid counters and malformed notifications preserve the file'
reject_snapshot 'malformed volunteer flag' 'Invalid volunteer application flag.' <<'DB'
META|3|2|1|1|1
USER|CLIENT|2|alex|demo|0|||
EVENT|VOLUNTEER|1|Cleanup|2099-01-01|Beach|2|PUBLISHED||Description|maybe|
DB
echo 'PASS  a malformed application flag cannot silently change a volunteer event'

# Allocate the final usable ID in each sequence, then reopen the same database.
cat >data/eventy.db <<'DB'
META|2147483646|2147483646|2147483646|2147483646|2147483645
USER|ADMIN|1|admin|demo|
DB
"$app" >session.log <<'COMMANDS'
register alex demo
login alex demo
add-balance 20
create-event ticketed Final 2099-01-01 Hall 10 2
logout
login admin demo
approve-request 2147483646
logout
login alex demo
buy-ticket 2147483646 1
exit
COMMANDS
expect 'Tickets purchased successfully. Total: 10'
grep -Fxq 'META|2147483647|2147483647|2147483647|2147483647|2147483647' data/eventy.db
cp data/eventy.db full.db
"$app" >session.log <<'COMMANDS'
register sam demo
login alex demo
create-event ticketed Another 2099-01-01 Hall 10 2
buy-ticket 2147483646 1
list-tickets
wallet
exit
COMMANDS
test "$(grep -c 'Stored identifier counter exhausted.' session.log)" -eq 3
expect 'Ticket #2147483646 | Final | count: 1 | paid: 10'
expect 'Balance: 10'
cmp full.db data/eventy.db
echo 'PASS  exhausted counters allow reloads and reject new allocations without changes'

# Two refunds need two notifications. A single ID cannot cover both.
cat >data/eventy.db <<'DB'
META|3|2|3|1|2147483646
USER|ADMIN|1|admin|demo|
USER|CLIENT|2|alex|demo|10|1,2|1|1
EVENT|TICKETED|1|Demo|2099-01-01|Hall|2|PUBLISHED||10|GENERAL|3|0|0|2|
TICKET|1|2|1|Demo|1|10|
TICKET|2|2|1|Demo|1|10|
DB
cp data/eventy.db before-cancel.db
"$app" >session.log <<'COMMANDS'
login alex demo
enter-event 1
cancel-event Refund
exit-event
exit
COMMANDS
expect 'Stored identifier counter exhausted.'
cmp before-cancel.db data/eventy.db
echo 'PASS  a cancellation with too few notification IDs leaves both tickets intact'

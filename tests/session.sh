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

echo 'INVALID' >>data/eventy.db
cp data/eventy.db damaged.db
if "$app" </dev/null >session.log 2>&1; then
    echo 'FAIL  malformed database was accepted' >&2
    exit 1
fi
expect 'Could not load data/eventy.db'
cmp damaged.db data/eventy.db
echo 'PASS  a malformed record causes a clean stop without overwriting data'

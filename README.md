# Eventy

A C++23 console application for publishing events, selling tickets and managing volunteers. Built for the Object-Oriented Programming Practicum at Sofia University.

What happens when a group asks for two seats and one has already sold? Eventy rejects the whole purchase, keeps the other seat free and leaves the buyer’s balance unchanged. The example below runs that case.

## Build and test

Use GNU Make and a C++23 compiler with `std::expected` and `std::ios::noreplace`. The commands below were tested with GCC 14 on Linux. No third-party libraries are required.

```sh
make -j2
make test
./eventy
```

The test target runs C++ checks and shell sessions in a temporary directory. It leaves your own database alone. On Linux, `make sanitize` rebuilds and runs the same checks with AddressSanitizer and UndefinedBehaviorSanitizer.

## Try a partial conflict

Start with an empty working directory so the first event and publication request both have ID 1. To try it without touching an existing save, run this from the repository root after building.

```sh
app="$PWD/eventy"
demo=$(mktemp -d)
(cd "$demo" && "$app" <<'COMMANDS'
register alex demo
login alex demo
add-balance 50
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
list-tickets
exit
COMMANDS
)
```

The first order costs 20. The second includes A1, which was already sold, so the wallet stays at 30. The seating chart marks A1 and B2 with `[X]`. A2 remains available. Run `(cd "$demo" && "$app")` to reopen the same session, then log in and type `list-tickets`.

## How the booking works

- [SeatingPlan](src/SeatingPlan.cpp) checks capacity, coordinates, duplicates and occupied seats before changing inventory. For a group of **k** seats, it sorts a copy and checks **m** occupied seats by binary search. This costs O(k log k + m log k) time and O(k) extra space for k ≥ 2. A single seat takes a direct scan. The ticket preserves the buyer’s original order.
- [EventySystem](src/EventySystem.cpp) dispatches commands by role. Type `help` for the current mode. Clients can create events, admins approve publication, and organizers can review volunteer applications or cancel an event and refund its tickets.
- [StorageService](src/StorageService.cpp) loads a snapshot at startup and saves on `exit` or end of input. A parse error stops startup to protect the old file. A completed write replaces the previous save only after the temporary file closes successfully.

The [seating tests](tests/seating.cpp) exercise both ticket modes and malformed seat lists. The [CLI tests](tests/session.sh) cover the purchase, restart, cancellation, refund and failed saves.

## Local demo limits

This is a single-process coursework project. Accounts and passwords are stored in plain text under `data/eventy.db`. Use disposable credentials and simulated balances only. The wallet uses floating-point arithmetic. Titles and addresses are single tokens, so use underscores for spaces. If a save is interrupted, back up both the database and any `.tmp` file before recovering the session.

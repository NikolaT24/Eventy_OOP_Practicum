# Eventy

Eventy is a C++23 ticketing application for the terminal. Organizers publish events through an approval process, sell general admission or assigned seats, and manage volunteer applications. Cancelling an event refunds its active tickets.

[Try a group reservation](https://nikolatopalov.com/work/eventy/#demo) · [Compare validation times](https://nikolatopalov.com/work/eventy/#performance) · [Read the seating code](src/SeatingPlan.cpp)

## A reservation that must fail

A buyer starts with a balance of 50. Tickets cost 10 each. The second purchase below includes one available seat and one that the buyer already owns.

| Request | Outcome | Occupied seats | Balance |
| --- | --- | --- | ---: |
| `buy-ticket 1 2 B2 A1` | Two seats booked | B2, A1 | 30 |
| `buy-ticket 1 2 A2 A1` | Rejected because A1 is taken | B2, A1 | 30 |

**A2 stays available.** The [session test](tests/session.sh) restarts the application, buys A2, cancels the event and checks that the buyer has 50 again.

## Build and run

Use GNU Make and a C++23 toolchain with `std::expected` and `std::ios::noreplace`. [CI](.github/workflows/verify.yml) uses GCC 14 on Linux. The build needs no third-party libraries.

```sh
make -j2
make test
./eventy
```

Type `help` to see the commands available to your role. Type `exit` to save and quit. On Linux, `make sanitize` rebuilds and runs the tests with AddressSanitizer and UndefinedBehaviorSanitizer.

<details>
<summary>Replay both purchases in an isolated session</summary>

Run this from the repository root after building. The temporary directory gives the demo a separate database, so the first publication request and event both have ID 1.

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

The chart marks A1 and B2 with `[X]`. Run `(cd "$demo" && "$app")` in the same shell to reopen the session. Log in with `login alex demo` and run `list-tickets` to check that the seat order survived the restart.

</details>

## How the application protects a booking

- [EventySystem](src/EventySystem.cpp) dispatches commands by role and checks the purchase before charging the buyer.
- [SeatingPlan](src/SeatingPlan.cpp) checks capacity and seat coordinates, sorts a copy of the request, rejects adjacent duplicates and looks up each occupied seat by binary search. The ticket keeps the buyer’s original order. For *k* requested seats and *m* occupied seats, validation takes O((*k* + *m*) log *k*) time and O(*k*) extra space for *k* ≥ 2. A single seat takes a linear scan.
- [StorageService](src/StorageService.cpp) loads the session at startup. On exit or end of input, it writes a temporary file and closes it successfully before replacing the previous save. Malformed records stop startup.

The [C++ tests](tests/seating.cpp) cover both ticket modes, duplicate requests, invalid seat labels and inconsistent saved inventories. The [CLI tests](tests/session.sh) also verify that a blocked save preserves the previous database. Both run through `make test` and use isolated test data.

## Scope

Developed for the Object-Oriented Programming Practicum at Sofia University. This single-process application stores accounts and passwords in plain text under `data/eventy.db` and represents balances using floating-point numbers. Use disposable credentials and simulated funds. Titles and addresses accept one token each, so use underscores for spaces. After an interrupted save, back up the database and any `.tmp` file before attempting recovery.

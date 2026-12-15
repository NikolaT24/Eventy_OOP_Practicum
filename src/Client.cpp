#include "Client.h"
#include <algorithm>
#include <cmath>
#include "EventyException.h"

namespace {
    double updatedBalance(double balance, double delta) {
        // Add whole cents before dividing, including when a large charge
        // leaves just one cent. Preserve fractional prices as supplied.
        if (balance < 1e13 && std::abs(delta) < 1e13) {
            const double before = std::round(balance * 100);
            const double change = std::round(delta * 100);
            if (before / 100 == balance && change / 100 == delta) {
                return (before + change) / 100;
            }
        }
        return balance + delta;
    }
}

Client::Client(int id, std::string username, std::string password,
               double balance,
               std::vector<int> ticketIds,
               std::vector<int> historyEventIds,
               std::vector<int> createdEventIds,
               std::vector<Notification> notifications)
    : User(id, std::move(username), std::move(password), std::move(notifications)),
      balance(balance),
      ticketIds(std::move(ticketIds)),
      historyEventIds(std::move(historyEventIds)),
      createdEventIds(std::move(createdEventIds)) {
    if (!std::isfinite(balance) || balance < 0) {
        throw ValidationException("Client balance must be finite and non-negative.");
    }
}

void Client::addUnique(std::vector<int>& values, int value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

UserRole Client::getRole() const {
    return UserRole::Client;
}

std::unique_ptr<User> Client::clone() const {
    return std::make_unique<Client>(*this);
}

double Client::getBalance() const {
    return balance;
}

const std::vector<int>& Client::getTicketIds() const {
    return ticketIds;
}

const std::vector<int>& Client::getHistoryEventIds() const {
    return historyEventIds;
}

const std::vector<int>& Client::getCreatedEventIds() const {
    return createdEventIds;
}

void Client::addBalance(double amount) {
    if (amount <= 0 || !std::isfinite(balance + amount)) {
        throw ValidationException("Deposit must be positive and leave a finite balance.");
    }

    balance = updatedBalance(balance, amount);
}

void Client::charge(double amount) {
    if (!std::isfinite(amount) || amount < 0) {
        throw ValidationException("Charge must be finite and non-negative.");
    }

    if (balance < amount) {
        throw InvalidStateException("Insufficient balance.");
    }

    balance = updatedBalance(balance, -amount);
}

void Client::refund(double amount) {
    if (amount < 0 || !std::isfinite(balance + amount)) {
        throw ValidationException("Refund must be non-negative and leave a finite balance.");
    }

    balance = updatedBalance(balance, amount);
}

void Client::addTicket(int ticketId) {
    addUnique(ticketIds, ticketId);
}

void Client::removeTicket(int ticketId) {
    std::erase(ticketIds, ticketId);
}

void Client::addHistoryEvent(int eventId) {
    addUnique(historyEventIds, eventId);
}

void Client::addCreatedEvent(int eventId) {
    addUnique(createdEventIds, eventId);
}

#include "StorageService.h"
#include <filesystem>
#include <fstream>
#include <limits>
#include <unordered_set>
#include "Admin.h"
#include "Client.h"
#include "EntityFactory.h"
#include "EventVisitor.h"
#include "Notification.h"
#include "Utils.h"

namespace {
    // A counter may skip deleted records, but it may never reuse an existing
    // identity. Check the complete snapshot so META can appear in any position.
    bool validIdentities(const UserRepository& users,
                         const EventRepository& events,
                         const RequestRepository& requests,
                         const TicketRepository& tickets,
                         const IdState& ids) {
        std::unordered_set<int> userIds, eventIds, ticketIds, requestIds, notificationIds;
        std::unordered_set<std::string> usernames;
        auto accept = [](std::unordered_set<int>& seen, int id, int next) {
            return id > 0 && id < next && seen.insert(id).second;
        };

        for (const auto& user : users.all()) {
            if (!accept(userIds, user->getId(), ids.nextUserId) ||
                user->getUsername().empty() || !usernames.insert(user->getUsername()).second) {
                return false;
            }
            for (const auto& notification : user->getNotifications()) {
                if (!accept(notificationIds, notification.getId(), ids.nextNotificationId)) {
                    return false;
                }
            }
        }
        for (const auto& event : events.all()) {
            if (!accept(eventIds, event->getId(), ids.nextEventId)) return false;
        }
        for (const auto& request : requests.all()) {
            if (!accept(requestIds, request->getId(), ids.nextRequestId)) return false;
        }
        for (const auto& ticket : tickets.all()) {
            if (!accept(ticketIds, ticket.getId(), ids.nextTicketId)) return false;
        }
        return true;
    }

    std::string encodeIds(const std::vector<int>& ids) {
        std::vector<std::string> values;
        values.reserve(ids.size());

        for (int id : ids) values.push_back(std::to_string(id));
        return utils::join(values, ',');
    }
}

StorageService::StorageService(std::string filePath)
    : filePath(std::move(filePath)) {}

std::expected<void, std::string> StorageService::load(
    UserRepository& users,
    EventRepository& events,
    RequestRepository& requests,
    TicketRepository& tickets,
    IdState& ids
) const {
    std::ifstream input(filePath);

    if (!input.is_open()) {
        std::error_code error;
        if (!std::filesystem::exists(filePath, error) && !error) return {};
        return std::unexpected("Cannot open existing storage for reading.");
    }

    // Replace the caller's state only after the entire file has been read.
    UserRepository loadedUsers;
    EventRepository loadedEvents;
    RequestRepository loadedRequests;
    TicketRepository loadedTickets;
    IdState loadedIds;
    bool hasMetadata = false;

    std::string line;
    int lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (utils::trim(line).empty()) continue;
        auto fields = utils::splitEscaped(line, '|');
        if (fields.front() == "META") {
            if (hasMetadata) return std::unexpected("Duplicate storage metadata.");
            hasMetadata = true;
        }
        auto result = loadRecord(fields, loadedUsers, loadedEvents, loadedRequests, loadedTickets, loadedIds);
        if (!result) {
            return std::unexpected("Line " + std::to_string(lineNumber) + ": " + result.error());
        }
    }

    if (input.bad()) return std::unexpected("Storage read failed.");
    if (!hasMetadata) return std::unexpected("Missing storage metadata.");
    if (!validIdentities(loadedUsers, loadedEvents, loadedRequests, loadedTickets, loadedIds)) {
        return std::unexpected("Duplicate or inconsistent stored identities.");
    }
    users = std::move(loadedUsers);
    events = std::move(loadedEvents);
    requests = std::move(loadedRequests);
    tickets = std::move(loadedTickets);
    ids = loadedIds;
    return {};
}

std::expected<void, std::string> StorageService::save(
    const UserRepository& users,
    const EventRepository& events,
    const RequestRepository& requests,
    const TicketRepository& tickets,
    const IdState& ids
) const {
    try {
        std::filesystem::path path(filePath);
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }

        // A short write must never truncate the last successful save.
        const auto temporary = filePath + ".tmp";
        std::ofstream output(temporary, std::ios::noreplace);
        if (!output.is_open()) {
            return std::unexpected("Cannot create " + temporary + ". Check for an unfinished save.");
        }

        output << utils::joinEscaped({
            "META",
            std::to_string(ids.nextUserId),
            std::to_string(ids.nextEventId),
            std::to_string(ids.nextTicketId),
            std::to_string(ids.nextRequestId),
            std::to_string(ids.nextNotificationId)
        }, '|') << '\n';

        for (const auto& user : users.all()) {
            if (const auto* client = dynamic_cast<const Client*>(user.get())) {
                output << utils::joinEscaped({
                    "USER", "CLIENT",
                    std::to_string(client->getId()),
                    client->getUsername(),
                    client->getPassword(),
                    utils::encodeDouble(client->getBalance()),
                    encodeIds(client->getTicketIds()),
                    encodeIds(client->getHistoryEventIds()),
                    encodeIds(client->getCreatedEventIds())
                }, '|') << '\n';
            } else if (const auto* admin = dynamic_cast<const Admin*>(user.get())) {
                output << utils::joinEscaped({
                    "USER", "ADMIN",
                    std::to_string(admin->getId()),
                    admin->getUsername(),
                    admin->getPassword(),
                    encodeIds(admin->getProcessedRequestIds())
                }, '|') << '\n';
            }

            for (const Notification& notification : user->getNotifications()) {
                output << utils::joinEscaped({
                    "NOTIFICATION",
                    std::to_string(user->getId()),
                    std::to_string(notification.getId()),
                    notification.getCreatedAt(),
                    notification.isRead() ? "1" : "0",
                    notification.getMessage()
                }, '|') << '\n';
            }
        }

        for (const auto& event : events.all()) {
            EventRecordVisitor visitor;
            event->accept(visitor);
            output << utils::joinEscaped(visitor.getRecord(), '|') << '\n';
        }

        for (const auto& request : requests.all()) {
            output << utils::joinEscaped(request->toRecord(), '|') << '\n';
        }

        for (const Ticket& ticket : tickets.all()) {
            output << utils::joinEscaped(ticket.toRecord(), '|') << '\n';
        }

        output.close();
        if (!output) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return std::unexpected("Storage write failed. The previous save is unchanged.");
        }
        std::filesystem::rename(temporary, path);
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}

std::expected<void, std::string> StorageService::loadRecord(
    const std::vector<std::string>& parts,
    UserRepository& users,
    EventRepository& events,
    RequestRepository& requests,
    TicketRepository& tickets,
    IdState& ids
) const {
    if (parts.empty()) return {};

    if (parts[0] == "META") {
        if (parts.size() != 6) return std::unexpected("Invalid metadata record.");

        auto userId = utils::toInt(parts[1]);
        auto eventId = utils::toInt(parts[2]);
        auto ticketId = utils::toInt(parts[3]);
        auto requestId = utils::toInt(parts[4]);
        auto notificationId = utils::toInt(parts[5]);

        if (!userId || !eventId || !ticketId || !requestId || !notificationId ||
            *userId <= 0 || *eventId <= 0 || *ticketId <= 0 || *requestId <= 0 || *notificationId <= 0) {
            return std::unexpected("Invalid metadata values.");
        }

        for (int next : {*userId, *eventId, *ticketId, *requestId, *notificationId}) {
            if (next == std::numeric_limits<int>::max()) {
                return std::unexpected("Stored identifier counter exhausted.");
            }
        }
        ids = {*userId, *eventId, *ticketId, *requestId, *notificationId};
        return {};
    }

    if (parts[0] == "USER") {
        auto user = EntityFactory::userFromRecord(parts);
        if (!user) return std::unexpected(user.error());
        users.add(std::move(*user));
        return {};
    }

    if (parts[0] == "NOTIFICATION") {
        if (parts.size() != 6) return std::unexpected("Invalid notification record.");

        auto userId = utils::toInt(parts[1]);
        auto id = utils::toInt(parts[2]);
        if (!userId || !id) return std::unexpected("Invalid notification ids.");

        if (parts[4] != "0" && parts[4] != "1") {
            return std::unexpected("Invalid notification read flag.");
        }
        User* user = users.findById(*userId);
        if (user == nullptr) return std::unexpected("Notification references an unknown user.");

        user->addNotification(Notification(*id, parts[5], parts[3], parts[4] == "1"));
        return {};
    }

    if (parts[0] == "EVENT") {
        auto event = EntityFactory::eventFromRecord(parts);
        if (!event) return std::unexpected(event.error());
        events.add(std::move(*event));
        return {};
    }

    if (parts[0] == "REQUEST") {
        auto request = EntityFactory::requestFromRecord(parts);
        if (!request) return std::unexpected(request.error());
        requests.add(std::move(*request));
        return {};
    }

    if (parts[0] == "TICKET") {
        auto ticket = EntityFactory::ticketFromRecord(parts);
        if (!ticket) return std::unexpected(ticket.error());
        tickets.add(std::move(*ticket));
        return {};
    }

    return std::unexpected("Unknown record type: " + parts[0]);
}

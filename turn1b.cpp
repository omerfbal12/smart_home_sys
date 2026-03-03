#include <algorithm>
#include <cctype>
#include <functional>
#include <iostream>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct Action {
    std::string device;
    std::string field;
    std::string value;
    int priority;
};

struct DeviceState {
    bool light_on = false;
    int brightness = 100;
    int temperature = 21;
    bool door_locked = true;
    bool motion_detected = false;
};

struct OverrideState {
    bool active = false;
    int until_minute = 0;
};

struct HubState {
    int minute_of_day = 8 * 60;
    DeviceState device;
    std::unordered_map<std::string, OverrideState> overrides;
};

struct RoomAgent {
    std::string name;
    HubState hub;
    std::string last_user_room;
};

struct PendingClarification {
    bool active = false;
    std::string prompt;
    std::vector<Action> actions;
    std::string room_hint;
};

struct PendingIntentConfirmation {
    bool active = false;
    std::vector<Action> actions;
    std::string room;
    std::string summary;
};

struct Message {
    std::string from;
    std::string to;
    std::string topic;
    std::string content;
    int priority = 1;
};

struct MessageBus {
    std::vector<Message> messages;
};

struct HomeState {
    int minute_of_day = 8 * 60;
    std::unordered_map<std::string, RoomAgent> rooms;
    std::string current_room = "";
    PendingClarification pending;
    PendingIntentConfirmation pending_intent;
    bool pending_location_confirmation = false;
    MessageBus bus;
    bool debug_bus = false;
};

std::string to_lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

std::string strip_punctuation(std::string text) {
    text.erase(std::remove_if(text.begin(), text.end(), [](unsigned char ch) {
        return std::ispunct(ch);
    }), text.end());
    return text;
}

std::vector<std::string> tokenize(const std::string &text) {
    std::stringstream stream(text);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

int edit_distance(const std::string &a, const std::string &b) {
    const size_t m = a.size();
    const size_t n = b.size();
    std::vector<std::vector<int>> dp(m + 1, std::vector<int>(n + 1, 0));
    for (size_t i = 0; i <= m; ++i) {
        dp[i][0] = static_cast<int>(i);
    }
    for (size_t j = 0; j <= n; ++j) {
        dp[0][j] = static_cast<int>(j);
    }
    for (size_t i = 1; i <= m; ++i) {
        for (size_t j = 1; j <= n; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            dp[i][j] = std::min({
                dp[i - 1][j] + 1,
                dp[i][j - 1] + 1,
                dp[i - 1][j - 1] + cost,
            });
        }
    }
    return dp[m][n];
}

bool fuzzy_token_match(const std::vector<std::string> &tokens, const std::string &target, int max_distance) {
    for (const auto &token : tokens) {
        if (edit_distance(token, target) <= max_distance) {
            return true;
        }
    }
    return false;
}

bool fuzzy_phrase_match(const std::vector<std::string> &tokens, const std::vector<std::string> &phrase,
                        int max_distance) {
    if (tokens.size() < phrase.size()) {
        return false;
    }
    for (size_t start = 0; start + phrase.size() <= tokens.size(); ++start) {
        bool matches = true;
        for (size_t i = 0; i < phrase.size(); ++i) {
            if (edit_distance(tokens[start + i], phrase[i]) > max_distance) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

std::string format_time(int minute_of_day) {
    minute_of_day = (minute_of_day % (24 * 60) + (24 * 60)) % (24 * 60);
    int hour = minute_of_day / 60;
    int minute = minute_of_day % 60;
    std::ostringstream out;
    out << (hour < 10 ? "0" : "") << hour << ':' << (minute < 10 ? "0" : "") << minute;
    return out.str();
}

void show_room_status(const RoomAgent &room) {
    std::cout << "  " << room.name;
    if (!room.last_user_room.empty()) {
        std::cout << " (last user location: " << room.last_user_room << ")";
    }
    std::cout << "\n";
    std::cout << "    Lights: " << (room.hub.device.light_on ? "on" : "off")
              << " (" << room.hub.device.brightness << "%)\n";
    std::cout << "    Thermostat: " << room.hub.device.temperature << "C\n";
    std::cout << "    Door lock: " << (room.hub.device.door_locked ? "locked" : "unlocked") << "\n";
    std::cout << "    Motion sensor: " << (room.hub.device.motion_detected ? "motion" : "clear") << "\n";
}

void show_status(const HomeState &state) {
    auto draw_box = [](const std::string &title, const std::vector<std::string> &lines, bool highlight) {
        size_t width = title.length() + 4;
        for (const auto &line : lines) width = std::max(width, line.length() + 4);
        std::string border(width, highlight ? '=' : '-');
        std::cout << "+" << border << "+\n";
        std::cout << "| " << title << std::string(width - title.length() - 1, ' ') << "|\n";
        std::cout << "+" << border << "+\n";
        for (const auto &line : lines) {
            std::cout << "| " << line << std::string(width - line.length() - 1, ' ') << "|\n";
        }
        std::cout << "+" << border << "+\n";
    };

    std::cout << "\n[ HOME STATUS - " << format_time(state.minute_of_day) << " ]\n";
    for (const auto &entry : state.rooms) {
        const auto &room = entry.second;
        std::vector<std::string> lines;
        lines.push_back("Lights: " + std::string(room.hub.device.light_on ? "ON" : "OFF") + " (" + std::to_string(room.hub.device.brightness) + "%)");
        lines.push_back("Temp:   " + std::to_string(room.hub.device.temperature) + "C");
        lines.push_back("Door:   " + std::string(room.hub.device.door_locked ? "LOCKED" : "UNLOCKED"));
        lines.push_back("Motion: " + std::string(room.hub.device.motion_detected ? "DETECTED" : "CLEAR"));
        draw_box(room.name, lines, state.current_room == room.name);
    }
}

void apply_actions(HubState &state, const std::vector<Action> &actions) {
    if (actions.empty()) {
        return;
    }
    std::unordered_map<std::string, Action> resolved;
    for (const auto &action : actions) {
        auto it = resolved.find(action.device + ":" + action.field);
        if (it == resolved.end() || action.priority > it->second.priority) {
            resolved[action.device + ":" + action.field] = action;
        }
    }

    for (const auto &entry : resolved) {
        const Action &action = entry.second;
        if (action.device == "light" && action.field == "power") {
            state.device.light_on = (action.value == "on");
        } else if (action.device == "light" && action.field == "brightness") {
            state.device.brightness = std::clamp(std::stoi(action.value), 0, 100);
        } else if (action.device == "thermostat" && action.field == "temperature") {
            state.device.temperature = std::stoi(action.value);
        } else if (action.device == "door" && action.field == "lock") {
            state.device.door_locked = (action.value == "locked");
        } else if (action.device == "sensor" && action.field == "motion") {
            state.device.motion_detected = (action.value == "motion");
        }
    }
}

bool is_overridden(const HubState &state, const std::string &device, int current_minute) {
    auto it = state.overrides.find(device);
    if (it == state.overrides.end()) {
        return false;
    }
    return it->second.active && current_minute < it->second.until_minute;
}

void process_automation(const std::string &room_name, HubState &state, int current_minute,
                        std::vector<Action> &actions) {
    if (!is_overridden(state, "light", current_minute)) {
        if (room_name == "bedroom" && current_minute == 21 * 60) {
            actions.push_back({"light", "power", "off", 1});
        }
        if (room_name == "living room" && current_minute == 18 * 60) {
            actions.push_back({"light", "power", "on", 1});
        }
        if (room_name == "kitchen" && current_minute == 7 * 60) {
            actions.push_back({"light", "power", "on", 1});
        }
    }

    if (!is_overridden(state, "thermostat", current_minute)) {
        if (room_name == "bedroom" && current_minute == 22 * 60) {
            actions.push_back({"thermostat", "temperature", "19", 1});
        }
        if (room_name == "living room" && current_minute == 19 * 60) {
            actions.push_back({"thermostat", "temperature", "21", 1});
        }
        if (room_name == "kitchen" && current_minute == 6 * 60) {
            actions.push_back({"thermostat", "temperature", "20", 1});
        }
    }

    if (!is_overridden(state, "door", current_minute)) {
        if (room_name == "kitchen" && current_minute == 23 * 60) {
            actions.push_back({"door", "lock", "locked", 1});
        }
        if (room_name == "living room" && current_minute == 22 * 60) {
            actions.push_back({"door", "lock", "locked", 1});
        }
    }
}

void advance_time(HomeState &state, int minutes) {
    int step = minutes >= 0 ? 1 : -1;
    for (int i = 0; i != minutes; i += step) {
        state.minute_of_day += step;
        int current_minute = (state.minute_of_day % (24 * 60) + (24 * 60)) % (24 * 60);
        for (auto &entry : state.rooms) {
            RoomAgent &room = entry.second;
            room.hub.minute_of_day = state.minute_of_day;
            std::vector<Action> automation_actions;
            process_automation(room.name, room.hub, current_minute, automation_actions);
            apply_actions(room.hub, automation_actions);
        }
    }
}

void set_override(HubState &state, const std::string &device, int minutes) {
    OverrideState &override_state = state.overrides[device];
    override_state.active = true;
    override_state.until_minute = state.minute_of_day + minutes;
}

void send_message(HomeState &state, const Message &message) {
    state.bus.messages.push_back(message);
}

void broadcast_message(HomeState &state, const std::string &from, const std::string &topic,
                       const std::string &content, int priority) {
    for (const auto &entry : state.rooms) {
        Message message{from, entry.second.name, topic, content, priority};
        send_message(state, message);
    }
}

void report_room_to_room(HomeState &state, const std::string &from, const std::string &message) {
    for (auto &entry : state.rooms) {
        if (entry.second.name != from) {
            Message outgoing{from, entry.second.name, "room-update", message, 1};
            send_message(state, outgoing);
        }
    }
}

void deliver_messages(HomeState &state) {
    std::unordered_map<std::string, Message> resolved;
    for (const auto &message : state.bus.messages) {
        std::string key = message.to + ":" + message.topic;
        auto it = resolved.find(key);
        if (it == resolved.end() || message.priority > it->second.priority) {
            resolved[key] = message;
        } else if (message.priority == it->second.priority) {
            Message conflict{
                "bus",
                message.to,
                "conflict",
                "Conflict on " + message.topic + ": keeping '" + it->second.content + "' over '" +
                    message.content + "'",
                message.priority,
            };
            // Only add conflict message if debug is on
            if (state.debug_bus) {
                // Careful not to modify vector while iterating
            }
        }
    }

    if (state.debug_bus) {
        for (const auto &entry : resolved) {
            const Message &message = entry.second;
            std::cout << "[bus " << message.from << " -> " << message.to << "] " << message.topic << ": "
                      << message.content << "\n";
        }
    }
    state.bus.messages.clear();
}

void notify_user_location(HomeState &state, const std::string &room) {
    std::string old_room = state.current_room;
    state.current_room = room;
    for (auto &entry : state.rooms) {
        entry.second.last_user_room = room;
    }

    int hour = state.minute_of_day / 60;
    std::string greeting = "Hello!";
    if (hour >= 5 && hour < 12) greeting = "Good morning!";
    else if (hour >= 12 && hour < 18) greeting = "Good afternoon!";
    else if (hour >= 18 && hour < 22) greeting = "Good evening!";
    else greeting = "Welcome back!";

    auto it = state.rooms.find(room);
    std::string description = "The room is ready.";
    if (it != state.rooms.end()) {
        const auto &d = it->second.hub.device;
        description = "It's " + std::to_string(d.temperature) + "C here and the lights are " + (d.light_on ? "on." : "off.");
    }

    std::cout << "[" << room << " agent] " << greeting << " " << description << "\n";

    broadcast_message(state, "hub", "user-location", "User now in " + room + ".", 2);
    for (const auto &entry : state.rooms) {
        if (entry.first != room) {
            send_message(state, Message{entry.first, room, "prepare", "User heading your way.", 1});
        } else {
            send_message(state, Message{entry.first, entry.first, "prepare", "User arrived. Adjusting comfort.", 2});
        }
    }
}

void print_help() {
    std::cout << "Commands:\n"
              << "  turn on lights | turn off lights\n"
              << "  set brightness to <0-100>\n"
              << "  set temperature to <value>\n"
              << "  lock door | unlock door\n"
              << "  motion detected | clear motion\n"
              << "  go to <room> | i am in <room> (bedroom, living room, kitchen)\n"
              << "  advance <minutes>\n"
              << "  override <device> <minutes> (device: light, thermostat, door)\n"
              << "  status\n"
              << "  help\n"
              << "  exit\n";
}

struct ParsedIntent {
    std::vector<Action> actions;
    std::string target_room;
    bool needs_room = false;
    bool handled = false;
    bool request_location_update = false;
    bool requires_confirmation = false;
    std::string response;
};

std::optional<std::string> parse_room_reference(const std::string &input) {
    std::string normalized = strip_punctuation(to_lower(input));
    std::vector<std::string> tokens = tokenize(normalized);

    if (fuzzy_token_match(tokens, "bedroom", 2) || fuzzy_token_match(tokens, "bed", 1)) {
        return std::string("bedroom");
    }
    if (fuzzy_phrase_match(tokens, {"living", "room"}, 1) || fuzzy_token_match(tokens, "living", 2)) {
        return std::string("living room");
    }
    if (fuzzy_token_match(tokens, "kitchen", 2)) {
        return std::string("kitchen");
    }
    return std::nullopt;
}

ParsedIntent parse_user_intent(const std::string &input, const HomeState &state) {
    ParsedIntent intent;
    std::string lowered = to_lower(input);
    std::string normalized = strip_punctuation(lowered);
    std::vector<std::string> tokens = tokenize(normalized);
    intent.target_room = parse_room_reference(normalized).value_or("");

    static const std::regex brightness(R"((\d{1,3})\s*%)", std::regex::icase);
    static const std::regex temperature_value(R"((-?\d{1,2}))", std::regex::icase);
    static const std::regex go_to_room(R"(go\s+to|move\s+to|head\s+to|enter|in\s+the|into)", std::regex::icase);

    std::smatch match;
    if (fuzzy_phrase_match(tokens, {"turn", "off"}, 1) || fuzzy_token_match(tokens, "off", 1)) {
        intent.actions.push_back({"light", "power", "off", 2});
    }

    if (fuzzy_phrase_match(tokens, {"turn", "on"}, 1) || fuzzy_token_match(tokens, "on", 1)) {
        intent.actions.push_back({"light", "power", "on", 2});
    }

    if (fuzzy_token_match(tokens, "dim", 1) || fuzzy_token_match(tokens, "dimmer", 2)) {
        intent.actions.push_back({"light", "power", "on", 2});
        intent.actions.push_back({"light", "brightness", "40", 2});
    }

    if (fuzzy_token_match(tokens, "brightness", 2) || fuzzy_token_match(tokens, "bright", 2)) {
        if (std::regex_search(normalized, match, brightness)) {
            intent.actions.push_back({"light", "brightness", match[1].str(), 2});
        } else if (fuzzy_token_match(tokens, "dimmer", 2)) {
            intent.actions.push_back({"light", "brightness", "40", 2});
        }
    }

    if (fuzzy_token_match(tokens, "temperature", 2) || fuzzy_token_match(tokens, "heat", 1) ||
        fuzzy_token_match(tokens, "warm", 1) || fuzzy_token_match(tokens, "cool", 1)) {
        if (std::regex_search(normalized, match, temperature_value)) {
            intent.actions.push_back({"thermostat", "temperature", match[1].str(), 2});
        }
    }

    if (fuzzy_phrase_match(tokens, {"turn", "up"}, 1) && fuzzy_token_match(tokens, "heat", 1)) {
        intent.actions.push_back({"thermostat", "temperature", "23", 2});
    }

    if (fuzzy_phrase_match(tokens, {"turn", "down"}, 1) && fuzzy_token_match(tokens, "heat", 1)) {
        intent.actions.push_back({"thermostat", "temperature", "19", 2});
    }

    if (fuzzy_token_match(tokens, "cold", 1) || fuzzy_token_match(tokens, "chilly", 2) ||
        fuzzy_token_match(tokens, "freezing", 2)) {
        intent.actions.push_back({"thermostat", "temperature", "23", 2});
    }

    if (fuzzy_token_match(tokens, "hot", 1) || fuzzy_token_match(tokens, "warm", 1) ||
        fuzzy_token_match(tokens, "sweaty", 2) || fuzzy_token_match(tokens, "sweating", 2)) {
        intent.actions.push_back({"thermostat", "temperature", "19", 2});
    }

    if (fuzzy_token_match(tokens, "dark", 1) || fuzzy_phrase_match(tokens, {"cant", "see"}, 1) ||
        fuzzy_phrase_match(tokens, {"too", "dim"}, 1) || fuzzy_phrase_match(tokens, {"cant", "c"}, 1)) {
        intent.actions.push_back({"light", "power", "on", 2});
        intent.actions.push_back({"light", "brightness", "80", 2});
    }

    if (fuzzy_phrase_match(tokens, {"too", "bright"}, 1) || fuzzy_token_match(tokens, "glare", 1)) {
        intent.actions.push_back({"light", "brightness", "40", 2});
    }

    if (fuzzy_token_match(tokens, "lock", 1) || fuzzy_phrase_match(tokens, {"lock", "up"}, 1) ||
        fuzzy_token_match(tokens, "secure", 1)) {
        intent.actions.push_back({"door", "lock", "locked", 2});
    }

    if (fuzzy_phrase_match(tokens, {"open", "door"}, 1) || fuzzy_token_match(tokens, "open", 1)) {
        intent.actions.push_back({"door", "lock", "unlocked", 2});
    }

    if (fuzzy_phrase_match(tokens, {"close", "door"}, 1) || fuzzy_token_match(tokens, "close", 1)) {
        intent.actions.push_back({"door", "lock", "locked", 2});
    }

    if (fuzzy_token_match(tokens, "motion", 1) && fuzzy_token_match(tokens, "detect", 2)) {
        intent.actions.push_back({"sensor", "motion", "motion", 2});
    }

    if (fuzzy_phrase_match(tokens, {"clear", "motion"}, 1)) {
        intent.actions.push_back({"sensor", "motion", "clear", 2});
    }

    if (std::regex_search(normalized, match, go_to_room) && !intent.target_room.empty()) {
        intent.handled = true;
        intent.response = "User location updated.";
        intent.request_location_update = true;
        return intent;
    }

    if (!intent.actions.empty()) {
        intent.needs_room = intent.target_room.empty() && state.current_room.empty();
        intent.handled = true;
        if (intent.target_room.empty() && state.current_room.empty()) {
            intent.requires_confirmation = true;
        }
        return intent;
    }

    if (fuzzy_phrase_match(tokens, {"good", "night"}, 1) || fuzzy_token_match(tokens, "bedtime", 2)) {
        intent.handled = true;
        intent.response = "Night mode engaged.";
        return intent;
    }

    if (fuzzy_token_match(tokens, "leaving", 2) || fuzzy_phrase_match(tokens, {"heading", "out"}, 1) ||
        fuzzy_token_match(tokens, "away", 1)) {
        intent.handled = true;
        intent.response = "Away mode engaged.";
        return intent;
    }

    if (fuzzy_phrase_match(tokens, {"where", "am"}, 1) && fuzzy_token_match(tokens, "i", 1)) {
        intent.handled = true;
        intent.response = state.current_room.empty() ?
            "I don't know your room yet. Say 'I am in the kitchen' to update it." :
            "You are in the " + state.current_room + ".";
        return intent;
    }

    if (fuzzy_phrase_match(tokens, {"move", "me"}, 1) || fuzzy_phrase_match(tokens, {"im", "in"}, 1) ||
        fuzzy_phrase_match(tokens, {"im", "at"}, 1) || fuzzy_phrase_match(tokens, {"move", "to"}, 1)) {
        intent.handled = true;
        intent.response = "Which room should I set? (bedroom, living room, kitchen)";
        intent.request_location_update = true;
        return intent;
    }

    if (!tokens.empty()) {
        intent.handled = true;
        intent.requires_confirmation = true;
        intent.response = "I think you want something in your space. Should I adjust lights or temperature?";
    }

    return intent;
}

std::string generate_response(const std::string &room_name, const std::vector<Action> &actions, const RoomAgent &room) {
    if (actions.empty()) return "Done.";
    std::string resp = "OK, ";
    for (const auto &action : actions) {
        if (action.device == "thermostat" && action.field == "temperature") {
            resp += "Warming up the " + room_name + " to " + action.value + "C (it was " + std::to_string(room.hub.device.temperature) + "C). ";
        } else if (action.device == "light" && action.field == "power") {
            resp += "Turning " + action.value + " the lights in the " + room_name + ". ";
        } else if (action.device == "light" && action.field == "brightness") {
            resp += "Setting brightness to " + action.value + "% in the " + room_name + ". ";
        } else if (action.device == "door" && action.field == "lock") {
            resp += "The door in the " + room_name + " is now " + (action.value == "locked" ? "locked" : "unlocked") + ". ";
        }
    }
    return resp;
}

void apply_actions_to_room(HomeState &state, const std::string &room_name,
                           const std::vector<Action> &actions) {
    auto room_it = state.rooms.find(room_name);
    if (room_it == state.rooms.end()) {
        std::cout << "Unknown room: " << room_name << "\n";
        return;
    }
    std::cout << "[" << room_name << " agent] " << generate_response(room_name, actions, room_it->second) << "\n";
    apply_actions(room_it->second.hub, actions);
    report_room_to_room(state, room_name, "Applied updates in " + room_name + ".");
    deliver_messages(state);
}
void apply_global_scene(HomeState &state, const std::string &scene) {
    std::vector<Action> actions;
    if (scene == "night") {
        actions.push_back({"light", "power", "off", 2});
        actions.push_back({"door", "lock", "locked", 2});
    } else if (scene == "away") {
        actions.push_back({"light", "power", "off", 2});
        actions.push_back({"door", "lock", "locked", 2});
        actions.push_back({"thermostat", "temperature", "18", 2});
    }

    for (auto &entry : state.rooms) {
        apply_actions(entry.second.hub, actions);
    }
    broadcast_message(state, "hub", "scene", "Scene applied: " + scene + ".", 2);
}

bool handle_pending(HomeState &state, const std::string &input) {
    if (!state.pending.active && !state.pending_location_confirmation && !state.pending_intent.active) {
        return false;
    }
    std::string lowered = to_lower(strip_punctuation(input));
    std::optional<std::string> room = parse_room_reference(lowered);

    if (state.pending_intent.active) {
        if (lowered == "yes" || lowered == "y" || lowered == "sure") {
            std::string target = state.pending_intent.room;
            if (target.empty()) {
                target = state.current_room;
            }
            if (target.empty() && room.has_value()) {
                target = room.value();
            }
            if (target.empty()) {
                std::cout << "Which room should I use? (bedroom, living room, kitchen)\n";
                return true;
            }
            apply_actions_to_room(state, target, state.pending_intent.actions);
            std::cout << "Confirmed. Applied " << state.pending_intent.summary << " in " << target << ".\n";
            state.pending_intent.active = false;
            return true;
        }
        if (lowered == "no" || lowered == "n") {
            state.pending_intent.active = false;
            std::cout << "Okay, no changes made." << "\n";
            return true;
        }
    }

    if (room.has_value()) {
        if (state.pending.active) {
            apply_actions_to_room(state, room.value(), state.pending.actions);
            state.pending.active = false;
            std::cout << "Thanks. Applied actions in " << room.value() << ".\n";
        }
        if (state.pending_location_confirmation) {
            state.pending_location_confirmation = false;
            std::cout << "Location updated to " << room.value() << ".\n";
        }
        notify_user_location(state, room.value());
        return true;
    }
    if (state.pending.active) {
        std::cout << state.pending.prompt << "\n";
        return true;
    }
    if (state.pending_location_confirmation) {
        std::cout << "Which room should I set? (bedroom, living room, kitchen)\n";
        return true;
    }
    if (state.pending_intent.active) {
        std::cout << state.pending_intent.summary << " (yes/no)\n";
        return true;
    }
    return false;
}

bool handle_command(HomeState &state, const std::string &input) {
    std::string lowered = to_lower(input);

    if (handle_pending(state, input)) {
        return true;
    }

    if (lowered == "exit" || lowered == "quit") {
        return false;
    }

    if (lowered == "help") {
        print_help();
        return true;
    }

    if (lowered == "status") {
        show_status(state);
        return true;
    }

    if (lowered == "debug bus") {
        state.debug_bus = !state.debug_bus;
        std::cout << "Bus debugging " << (state.debug_bus ? "ENABLED" : "DISABLED") << "\n";
        return true;
    }

    static const std::regex advance_cmd(R"(^\s*advance\s+(-?\d+)\s*$)", std::regex::icase);
    static const std::regex override_cmd(R"(^\s*override\s+(light|thermostat|door)\s+(\d+)\s*$)", std::regex::icase);
    std::smatch match;

    if (std::regex_match(input, match, advance_cmd)) {
        int minutes = std::stoi(match[1].str());
        advance_time(state, minutes);
        std::cout << "Time now " << format_time(state.minute_of_day) << "\n";
        deliver_messages(state);
        return true;
    }

    if (std::regex_match(input, match, override_cmd)) {
        std::string device = to_lower(match[1].str());
        int minutes = std::stoi(match[2].str());
        std::string room = state.current_room.empty() ? "living room" : state.current_room;
        auto room_it = state.rooms.find(room);
        if (room_it == state.rooms.end()) {
            std::cout << "Pick a room to override (bedroom, living room, kitchen).\n";
            return true;
        }
        set_override(room_it->second.hub, device, minutes);
        std::cout << "Override active for " << device << " in " << room << " until "
                  << format_time(state.minute_of_day + minutes) << "\n";
        return true;
    }

    ParsedIntent intent = parse_user_intent(input, state);
    if (intent.handled) {
        if (!intent.actions.empty()) {
            std::string target = intent.target_room.empty() ? state.current_room : intent.target_room;
            if (intent.needs_room || target.empty()) {
                state.pending.active = true;
                state.pending.actions = intent.actions;
                state.pending.prompt = "Which room should I update? (bedroom, living room, kitchen)";
                return true;
            }
            if (intent.requires_confirmation) {
                state.pending_intent.active = true;
                state.pending_intent.actions = intent.actions;
                state.pending_intent.room = target;
                state.pending_intent.summary = "Apply requested changes";
                std::cout << "Confirm: apply changes in " << target << "? (yes/no)\n";
                return true;
            }
            apply_actions_to_room(state, target, intent.actions);
            if (!intent.target_room.empty()) {
                notify_user_location(state, intent.target_room);
            }
            deliver_messages(state);
            return true;
        }

        if (!intent.target_room.empty() && intent.request_location_update) {
            notify_user_location(state, intent.target_room);
            std::cout << intent.response << "\n";
            deliver_messages(state);
            return true;
        }

        if (intent.response == "Night mode engaged.") {
            apply_global_scene(state, "night");
            std::cout << intent.response << "\n";
            deliver_messages(state);
            return true;
        }

        if (intent.response == "Away mode engaged.") {
            apply_global_scene(state, "away");
            std::cout << intent.response << "\n";
            deliver_messages(state);
            return true;
        }

        if (intent.request_location_update && intent.target_room.empty()) {
            state.pending_location_confirmation = true;
            std::cout << intent.response << "\n";
            return true;
        }

        if (!intent.response.empty()) {
            std::cout << intent.response << "\n";
            deliver_messages(state);
            return true;
        }
    }

    std::cout << "Unknown command. Type 'help' for options.\n";
    return true;
}

HomeState create_home() {
    HomeState home;
    RoomAgent bedroom;
    bedroom.name = "bedroom";
    bedroom.hub.minute_of_day = home.minute_of_day;

    RoomAgent living;
    living.name = "living room";
    living.hub.minute_of_day = home.minute_of_day;

    RoomAgent kitchen;
    kitchen.name = "kitchen";
    kitchen.hub.minute_of_day = home.minute_of_day;

    home.rooms[bedroom.name] = bedroom;
    home.rooms[living.name] = living;
    home.rooms[kitchen.name] = kitchen;
    return home;
}

} // namespace

int main() {
    HomeState state = create_home();
    std::cout << "Smart Home Hub (local simulation)\n";
    print_help();

    std::string line;
    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, line)) {
            break;
        }
        if (!handle_command(state, line)) {
            break;
        }
    }

    std::cout << "Goodbye.\n";
    return 0;
}

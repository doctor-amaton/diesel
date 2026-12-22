// D5e-3: the AT-SPI bridge — raw D-Bus, hand-rolled (the hand-rolled ethos:
// libatspi is CLIENT-SIDE ONLY — event listeners for consumers — so the
// server side is written here against the protocol as introspected from the
// LIVE registry on this box, never guessed).
//
// The flow (all probed 2026-12-22):
//   1. session bus -> org.a11y.Bus.GetAddress -> the a11y bus address.
//   2. connect to the a11y bus; take the connection's unique name.
//   3. expose one D-Bus object per tree node (org.a11y.atspi.Accessible),
//      wrapped in an APPLICATION-role root named app_name.
//   4. org.a11y.atspi.Socket.Embed(plug: (bus, path)) on the registry root —
//      the registration handshake; the registry wraps the plug as a desktop
//      child and screen readers walk into it.
//   5. dispatch() serves method calls as screen readers query them.
//
// The ARIA -> AT-SPI enum values below were verified against
// atspi-constants.h 2.62.2 AND cross-checked via GObject introspection (a
// separate compilation of the same header) — probed, never guessed.
#include <diesel/at_spi_bridge.hpp>

#include <dbus/dbus.h>

#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace diesel {
namespace {

// --- ARIA -> AT-SPI translation tables -------------------------------------
// Unknown roles map to INVALID (honest: no invention); unknown states are
// ignored. The engine carries the MEANING; this is the translation.

struct RoleEntry {
    const char* aria;
    uint32_t atspi;
    const char* name;
};

constexpr uint32_t kRoleInvalid = 0;
constexpr uint32_t kRoleApplication = 75;
constexpr uint32_t kRoleButton = 43;    // ATSPI_ROLE_BUTTON (PUSH_BUTTON alias)
constexpr uint32_t kRoleText = 61;      // ATSPI_ROLE_TEXT (textbox -> text)
constexpr uint32_t kRoleList = 31;
constexpr uint32_t kRoleListItem = 32;
constexpr uint32_t kRoleStatic = 116;   // ATSPI_ROLE_STATIC (text -> static)
constexpr uint32_t kRoleLabel = 29;
constexpr uint32_t kRoleSection = 85;
constexpr uint32_t kRolePanel = 39;
constexpr uint32_t kRoleWindow = 69;
constexpr uint32_t kRoleFrame = 23;

const RoleEntry kRoles[] = {
    {"button", kRoleButton, "button"},
    {"textbox", kRoleText, "text"},
    {"list", kRoleList, "list"},
    {"listitem", kRoleListItem, "list item"},
    {"text", kRoleStatic, "static"},
    {"label", kRoleLabel, "label"},
    {"section", kRoleSection, "section"},
    {"panel", kRolePanel, "panel"},
    {"window", kRoleWindow, "window"},
    {"frame", kRoleFrame, "frame"},
    {"application", kRoleApplication, "application"},
};

// AT-SPI state bits (bitflags — atspi-constants.h).
constexpr uint32_t kStateEnabled = 8;
constexpr uint32_t kStateSensitive = 24;
constexpr uint32_t kStateVisible = 30;
constexpr uint32_t kStateShowing = 25;
constexpr uint32_t kStateFocusable = 11;
constexpr uint32_t kStateChecked = 4;
constexpr uint32_t kStateSelected = 23;
constexpr uint32_t kStateEditable = 7;
constexpr uint32_t kStateExpandable = 9;
constexpr uint32_t kStateMultiLine = 17;
constexpr uint32_t kStateRequired = 33;

struct StateEntry {
    const char* aria;
    uint32_t atspi;
};

const StateEntry kStates[] = {
    {"editable", kStateEditable},
    {"checked", kStateChecked},
    {"selected", kStateSelected},
    {"expandable", kStateExpandable},
    {"multiline", kStateMultiLine},
    {"required", kStateRequired},
};

// --- The exposed node: one D-Bus object's data ------------------------------

struct Node {
    std::string path;                 // /org/a11y/atspi/accessible/<dfs index>
    std::string bus_name;             // this bridge's name on the a11y bus
    std::string app_root_path;        // the APPLICATION root's path
    std::string parent_bus;           // parent's bus ("" = unknown)
    std::string parent_path;          // parent's path
    int32_t index_in_parent = 0;
    uint32_t role = kRoleInvalid;
    std::string role_name;
    std::string name;                 // the accessible name (ARIA label)
    std::vector<uint32_t> states;     // AT-SPI state bits
    std::vector<std::string> children; // children's paths (document order)
    bool is_app_root = false;
};

// --- Marshalling helpers ----------------------------------------------------

void send_reply(DBusConnection* conn, DBusMessage* msg) {
    DBusMessage* reply = dbus_message_new_method_return(msg);
    if (reply) {
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
    }
}

void send_error(DBusConnection* conn, DBusMessage* msg, const char* name,
                const char* text) {
    DBusMessage* err = dbus_message_new_error(msg, name, text);
    if (err) {
        dbus_connection_send(conn, err, nullptr);
        dbus_message_unref(err);
    }
}

// Append one (bus, path) object reference as a struct into `container`.
void append_child_ref(DBusMessageIter* container, const std::string& bus,
                      const std::string& path) {
    DBusMessageIter st;
    dbus_message_iter_open_container(container, DBUS_TYPE_STRUCT, nullptr, &st);
    const char* b = bus.c_str();
    const char* p = path.c_str();
    dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &b);
    dbus_message_iter_append_basic(&st, DBUS_TYPE_OBJECT_PATH, &p);
    dbus_message_iter_close_container(container, &st);
}

// --- org.a11y.atspi.Accessible method serving --------------------------------

DBusHandlerResult handle_accessible(DBusConnection* conn, DBusMessage* msg,
                                    Node* node, const std::string& member) {
    if (member == "GetRole") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_UINT32, &node->role);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetRoleName" || member == "GetLocalizedRoleName") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        const char* name = node->role_name.c_str();
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &name);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetState") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "u", &arr);
        for (uint32_t s : node->states) {
            dbus_message_iter_append_basic(&arr, DBUS_TYPE_UINT32, &s);
        }
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetChildren") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "(so)", &arr);
        for (const auto& child : node->children) {
            append_child_ref(&arr, node->bus_name, child);
        }
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetChildAtIndex") {
        int32_t index = 0;
        dbus_message_get_args(msg, nullptr, DBUS_TYPE_INT32, &index,
                              DBUS_TYPE_INVALID);
        if (index < 0 || index >= static_cast<int32_t>(node->children.size())) {
            send_error(conn, msg, DBUS_ERROR_INVALID_ARGS, "index out of range");
            return DBUS_HANDLER_RESULT_HANDLED;
        }
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        append_child_ref(&iter, node->bus_name,
                         node->children[static_cast<size_t>(index)]);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetIndexInParent") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        int32_t i = node->index_in_parent;
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_INT32, &i);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetApplication") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        append_child_ref(&iter, node->bus_name, node->app_root_path);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetInterfaces") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "s", &arr);
        const char* iface = "org.a11y.atspi.Accessible";
        dbus_message_iter_append_basic(&arr, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetRelationSet") {
        // Empty a(ua(so)) — no relations for D5e-3.
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "(ua(so))",
                                         &arr);
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetAttributes") {
        // Empty a{ss} — ARIA attributes ride here in a later refinement.
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{ss}", &arr);
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    send_error(conn, msg, DBUS_ERROR_UNKNOWN_METHOD, "unsupported method");
    return DBUS_HANDLER_RESULT_HANDLED;
}

// --- org.freedesktop.DBus.Properties method serving --------------------------

DBusHandlerResult handle_properties(DBusConnection* conn, DBusMessage* msg,
                                    Node* node, const std::string& member) {
    if (member == "Get") {
        const char* want_iface = nullptr;
        const char* want_prop = nullptr;
        if (!dbus_message_get_args(msg, nullptr, DBUS_TYPE_STRING, &want_iface,
                                   DBUS_TYPE_STRING, &want_prop,
                                   DBUS_TYPE_INVALID) ||
            !want_prop) {
            send_error(conn, msg, DBUS_ERROR_INVALID_ARGS, "expected (s, s)");
            return DBUS_HANDLER_RESULT_HANDLED;
        }
        std::string prop = want_prop;
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter var;
        if (prop == "Name") {
            dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "s",
                                             &var);
            const char* v = node->name.c_str();
            dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
            dbus_message_iter_close_container(&iter, &var);
        } else if (prop == "Description" || prop == "Locale" ||
                   prop == "AccessibleId" || prop == "HelpText") {
            dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "s",
                                             &var);
            const char* v = "";
            dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
            dbus_message_iter_close_container(&iter, &var);
        } else if (prop == "ChildCount") {
            dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "i",
                                             &var);
            int32_t v = static_cast<int32_t>(node->children.size());
            dbus_message_iter_append_basic(&var, DBUS_TYPE_INT32, &v);
            dbus_message_iter_close_container(&iter, &var);
        } else if (prop == "Parent") {
            dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "(so)",
                                             &var);
            const char* b = node->parent_bus.c_str();
            const char* p = node->parent_path.c_str();
            dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &b);
            dbus_message_iter_append_basic(&var, DBUS_TYPE_OBJECT_PATH, &p);
            dbus_message_iter_close_container(&iter, &var);
        } else {
            dbus_message_unref(reply);
            send_error(conn, msg, DBUS_ERROR_INVALID_ARGS, "unknown property");
            return DBUS_HANDLER_RESULT_HANDLED;
        }
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (member == "GetAll") {
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter iter;
        dbus_message_iter_init_append(reply, &iter);
        DBusMessageIter arr;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &arr);
        auto add_string = [&arr](const char* key, const std::string& value) {
            DBusMessageIter st;
            dbus_message_iter_open_container(&arr, DBUS_TYPE_STRUCT, nullptr,
                                             &st);
            dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &key);
            DBusMessageIter var;
            dbus_message_iter_open_container(&st, DBUS_TYPE_VARIANT, "s", &var);
            const char* v = value.c_str();
            dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
            dbus_message_iter_close_container(&st, &var);
            dbus_message_iter_close_container(&arr, &st);
        };
        auto add_int = [&arr](const char* key, int32_t value) {
            DBusMessageIter st;
            dbus_message_iter_open_container(&arr, DBUS_TYPE_STRUCT, nullptr,
                                             &st);
            dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &key);
            DBusMessageIter var;
            dbus_message_iter_open_container(&st, DBUS_TYPE_VARIANT, "i", &var);
            dbus_message_iter_append_basic(&var, DBUS_TYPE_INT32, &value);
            dbus_message_iter_close_container(&st, &var);
            dbus_message_iter_close_container(&arr, &st);
        };
        auto add_ref = [&arr, &node](const char* key) {
            DBusMessageIter st;
            dbus_message_iter_open_container(&arr, DBUS_TYPE_STRUCT, nullptr,
                                             &st);
            dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &key);
            DBusMessageIter var;
            dbus_message_iter_open_container(&st, DBUS_TYPE_VARIANT, "(so)",
                                             &var);
            const char* b = node->parent_bus.c_str();
            const char* p = node->parent_path.c_str();
            dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &b);
            dbus_message_iter_append_basic(&var, DBUS_TYPE_OBJECT_PATH, &p);
            dbus_message_iter_close_container(&st, &var);
            dbus_message_iter_close_container(&arr, &st);
        };
        add_string("Name", node->name);
        add_string("Description", "");
        add_int("ChildCount", static_cast<int32_t>(node->children.size()));
        add_ref("Parent");
        add_string("Locale", "");
        add_string("AccessibleId", "");
        add_string("HelpText", "");
        dbus_message_iter_close_container(&iter, &arr);
        dbus_connection_send(conn, reply, nullptr);
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    send_error(conn, msg, DBUS_ERROR_UNKNOWN_METHOD, "unsupported method");
    return DBUS_HANDLER_RESULT_HANDLED;
}

// --- The object-path dispatch ------------------------------------------------

DBusHandlerResult node_method_call(DBusConnection* conn, DBusMessage* msg,
                                   void* user_data) {
    Node* node = static_cast<Node*>(user_data);
    const char* iface = dbus_message_get_interface(msg);
    const char* member = dbus_message_get_member(msg);
    if (iface && std::strcmp(iface, "org.a11y.atspi.Accessible") == 0) {
        return handle_accessible(conn, msg, node, member ? member : "");
    }
    if (iface && std::strcmp(iface, "org.freedesktop.DBus.Properties") == 0) {
        return handle_properties(conn, msg, node, member ? member : "");
    }
    send_error(conn, msg, DBUS_ERROR_UNKNOWN_INTERFACE, "unsupported interface");
    return DBUS_HANDLER_RESULT_HANDLED;
}

const DBusObjectPathVTable kNodeVTable = {
    nullptr,           // unregister_function
    node_method_call,  // message_function
    nullptr,           // dbus_internal_pad1
    nullptr,           // dbus_internal_pad2
};

// --- ARIA semantics -> node fields -------------------------------------------

void map_aria(const Component& comp, Node& node) {
    node.name = comp.label();
    const std::string& aria = comp.role();
    node.role = kRoleInvalid;
    node.role_name.clear();
    for (const auto& entry : kRoles) {
        if (aria == entry.aria) {
            node.role = entry.atspi;
            node.role_name = entry.name;
            break;
        }
    }
    // Base states: a visible, showing widget — ENABLED + SENSITIVE unless the
    // component declares itself disabled (AT-SPI has no DISABLED state;
    // absence of ENABLED/SENSITIVE is the disabled signal).
    if (!comp.state("disabled")) {
        node.states.push_back(kStateEnabled);
        node.states.push_back(kStateSensitive);
    }
    node.states.push_back(kStateVisible);
    node.states.push_back(kStateShowing);
    // Focusable: the first-class flag OR the named state (the bridge reads
    // the LIVE component, so both count).
    if (comp.is_focusable() || comp.state("focusable")) {
        node.states.push_back(kStateFocusable);
    }
    for (const auto& entry : kStates) {
        if (comp.state(entry.aria)) {
            node.states.push_back(entry.atspi);
        }
    }
}

// --- The tree build + registration -------------------------------------------

void build_node_tree(DBusConnection* conn,
                     std::vector<std::unique_ptr<Node>>& nodes,
                     const std::string& bus_name, std::string& app_root_path,
                     Component& root, const std::string& app_name) {
    int next_path = 1;

    // The APPLICATION root: the plug Socket.Embed registers; its parent is
    // the registry's desktop root (the well-known registry name).
    auto app_root = std::make_unique<Node>();
    app_root->path =
        "/org/a11y/atspi/accessible/" + std::to_string(next_path++);
    app_root->role = kRoleApplication;
    app_root->role_name = "application";
    app_root->name = app_name;
    app_root->is_app_root = true;
    app_root->bus_name = bus_name;
    app_root->parent_bus = "org.a11y.atspi.Registry";
    app_root->parent_path = "/org/a11y/atspi/accessible/root";
    app_root_path = app_root->path;
    app_root->app_root_path = app_root_path;
    Node* app_root_raw = app_root.get();
    nodes.push_back(std::move(app_root));

    // The user's tree, depth-first, document order.
    std::function<Node*(Component&, Node*)> build =
        [&](Component& comp, Node* parent) -> Node* {
        auto node = std::make_unique<Node>();
        node->path =
            "/org/a11y/atspi/accessible/" + std::to_string(next_path++);
        node->bus_name = bus_name;
        node->app_root_path = app_root_path;
        map_aria(comp, *node);
        node->parent_bus = bus_name;
        node->parent_path = parent->path;
        node->index_in_parent = static_cast<int32_t>(parent->children.size());
        Node* raw = node.get();
        parent->children.push_back(raw->path);
        nodes.push_back(std::move(node));
        for (const auto& child : comp.children()) {
            if (child) {
                build(*child, raw);
            }
        }
        return raw;
    };
    build(root, app_root_raw);

    // Register every node's D-Bus object path (one shared vtable; the node
    // is the user_data).
    for (auto& node : nodes) {
        dbus_connection_register_object_path(
            conn, node->path.c_str(), &kNodeVTable, node.get());
    }
}

// --- The Socket.Embed / Unembed handshake ------------------------------------

bool socket_call(DBusConnection* conn, const std::string& method,
                 const std::string& bus_name, const std::string& app_root_path,
                 int timeout_ms) {
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* msg = dbus_message_new_method_call(
        "org.a11y.atspi.Registry", "/org/a11y/atspi/accessible/root",
        "org.a11y.atspi.Socket", method.c_str());
    if (!msg) return false;
    DBusMessageIter iter;
    dbus_message_iter_init_append(msg, &iter);
    append_child_ref(&iter, bus_name, app_root_path);
    DBusMessage* reply =
        dbus_connection_send_with_reply_and_block(conn, msg, timeout_ms, &err);
    dbus_message_unref(msg);
    bool ok = reply != nullptr;
    if (!ok && dbus_error_is_set(&err)) dbus_error_free(&err);
    if (reply) dbus_message_unref(reply);
    return ok;
}

} // namespace

// --- AtSpiBridge -------------------------------------------------------------

struct AtSpiBridge::Impl {
    DBusConnection* conn = nullptr;
    std::string bus_name;
    std::string app_root_path;
    std::vector<std::unique_ptr<Node>> nodes;
    bool started = false;
};

AtSpiBridge::AtSpiBridge() : impl_(new Impl()) {}

AtSpiBridge::~AtSpiBridge() {
    stop();
    delete impl_;
}

bool AtSpiBridge::start(Component& root, const std::string& app_name) {
    if (impl_->conn) {
        return true; // already running — idempotent
    }

    // 1. The session bus hands out the a11y bus address.
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* session = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (!session || dbus_error_is_set(&err)) {
        if (dbus_error_is_set(&err)) dbus_error_free(&err);
        if (session) {
            dbus_connection_unref(session); // shared — unref, never close
        }
        return false;
    }
    DBusMessage* call = dbus_message_new_method_call(
        "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress");
    DBusMessage* reply =
        dbus_connection_send_with_reply_and_block(session, call, 2000, &err);
    dbus_message_unref(call);
    std::string address;
    if (reply && !dbus_error_is_set(&err)) {
        const char* s = nullptr;
        dbus_message_get_args(reply, &err, DBUS_TYPE_STRING, &s,
                              DBUS_TYPE_INVALID);
        if (s) address = s;
    }
    if (dbus_error_is_set(&err)) dbus_error_free(&err);
    if (reply) dbus_message_unref(reply);
    // dbus_bus_get returns a SHARED connection — unref, never close (closing
    // a shared connection aborts; only private connections from
    // dbus_connection_open_private are closed).
    dbus_connection_unref(session);
    if (address.empty()) return false;

    // 2. Connect to the a11y bus. OPEN_PRIVATE, not open: dbus_connection_open
    // returns a connection that dbus_connection_close REFUSES (the shared-
    // connection check aborts) — open_private is the own-your-connection API
    // (probed on libdbus 1.16.4; the man page does not spell this out).
    DBusConnection* conn = dbus_connection_open_private(address.c_str(), &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        return false;
    }
    if (!conn) return false;
    dbus_connection_set_exit_on_disconnect(conn, FALSE);

    // REGISTER (Hello): open_private authenticates but does NOT send Hello —
    // without it the connection has NO unique name and the daemon routes
    // nothing from it (probed: Embed timed out on an unregistered connection;
    // with Hello the unique name lands and Embed succeeds).
    dbus_error_init(&err);
    dbus_bus_register(conn, &err);
    if (dbus_error_is_set(&err)) {
        dbus_error_free(&err);
        dbus_connection_close(conn);
        dbus_connection_unref(conn);
        return false;
    }
    impl_->conn = conn;

    // 3. The connection's unique name is the tree's bus coordinate.
    const char* name = dbus_bus_get_unique_name(conn);
    impl_->bus_name = name ? name : "";

    // 4. Build + register the tree (one D-Bus object per node).
    build_node_tree(conn, impl_->nodes, impl_->bus_name, impl_->app_root_path,
                    root, app_name);

    // 5. The registration handshake: Socket.Embed.
    if (!socket_call(conn, "Embed", impl_->bus_name, impl_->app_root_path,
                     5000)) {
        stop();
        return false;
    }

    impl_->started = true;
    return true;
}

void AtSpiBridge::dispatch(int timeout_ms) {
    if (!impl_->conn) return;
    dbus_connection_read_write_dispatch(impl_->conn, timeout_ms);
}

void AtSpiBridge::stop() {
    if (!impl_->conn) return;
    // Unembed (best effort — the registry may already be gone).
    socket_call(impl_->conn, "Unembed", impl_->bus_name, impl_->app_root_path,
                1000);
    for (auto& node : impl_->nodes) {
        dbus_connection_unregister_object_path(impl_->conn,
                                               node->path.c_str());
    }
    impl_->nodes.clear();
    dbus_connection_close(impl_->conn);
    dbus_connection_unref(impl_->conn);
    impl_->conn = nullptr;
    impl_->bus_name.clear();
    impl_->app_root_path.clear();
    impl_->started = false;
}

const std::string& AtSpiBridge::bus_name() const { return impl_->bus_name; }

const std::string& AtSpiBridge::app_root_path() const {
    return impl_->app_root_path;
}

} // namespace diesel
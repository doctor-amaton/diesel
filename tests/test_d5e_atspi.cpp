#if !defined(__linux__)
#include <cstdio>

int main() {
    std::printf("test_d5e_atspi: SKIP (not Linux — AT-SPI is the Linux a11y bus)\n");
    return 0;
}

#else
// D5e-3 — the AT-SPI BRIDGE: a component tree's ARIA semantics exposed to the
// Linux accessibility bus. The live rung of D5e: register with the running
// a11y bus via the org.a11y.atspi.Socket.Embed handshake, then QUERY the
// exposed tree back over D-Bus from a second connection — the screen reader's
// view. Skips honestly when no a11y bus is up (headless CI); FAILS when the
// bus is up but the bridge cannot register.
//
// The enum values asserted below (roles/states) were verified against
// atspi-constants.h 2.62.2 AND cross-checked via GObject introspection —
// probed, never guessed.
//
// RED first: AtSpiBridge does not exist.
#include <diesel/at_spi_bridge.hpp>
#include <diesel/component.hpp>

#include <dbus/dbus.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

// The A11Y bus address via the session bus (org.a11y.Bus.GetAddress -> s).
// Empty = no a11y bus reachable.
std::string a11y_address() {
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* session = dbus_bus_get(DBUS_BUS_SESSION, &err);
    if (!session || dbus_error_is_set(&err)) {
        if (dbus_error_is_set(&err)) dbus_error_free(&err);
        if (session) {
            dbus_connection_unref(session); // shared — unref, never close
        }
        return "";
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
    // a shared connection aborts the process; only private connections from
    // dbus_connection_open are closed).
    dbus_connection_unref(session);
    return address;
}

// A blocking method call on the test's own connection (the bridge's serve
// thread answers it). nullptr on failure.
DBusMessage* call_method(DBusConnection* conn, const std::string& dest,
                         const std::string& path, const std::string& iface,
                         const std::string& method) {
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* msg =
        dbus_message_new_method_call(dest.c_str(), path.c_str(), iface.c_str(),
                                     method.c_str());
    DBusMessage* reply =
        dbus_connection_send_with_reply_and_block(conn, msg, 5000, &err);
    dbus_message_unref(msg);
    if (!reply && dbus_error_is_set(&err)) dbus_error_free(&err);
    return reply;
}

bool get_role(DBusConnection* conn, const std::string& dest,
              const std::string& path, uint32_t& out) {
    DBusMessage* reply = call_method(
        conn, dest, path, "org.a11y.atspi.Accessible", "GetRole");
    if (!reply) return false;
    DBusError err;
    dbus_error_init(&err);
    bool ok = dbus_message_get_args(reply, &err, DBUS_TYPE_UINT32, &out,
                                    DBUS_TYPE_INVALID);
    if (!ok && dbus_error_is_set(&err)) dbus_error_free(&err);
    dbus_message_unref(reply);
    return ok;
}

bool get_states(DBusConnection* conn, const std::string& dest,
                const std::string& path, std::vector<uint32_t>& out) {
    DBusMessage* reply = call_method(
        conn, dest, path, "org.a11y.atspi.Accessible", "GetState");
    if (!reply) return false;
    DBusMessageIter arr;
    if (dbus_message_iter_init(reply, &arr)) {
        DBusMessageIter elem;
        dbus_message_iter_recurse(&arr, &elem); // elem at the first uint32
        while (dbus_message_iter_get_arg_type(&elem) != DBUS_TYPE_INVALID) {
            uint32_t v = 0;
            dbus_message_iter_get_basic(&elem, &v);
            out.push_back(v);
            dbus_message_iter_next(&elem);
        }
    }
    dbus_message_unref(reply);
    return true;
}

// GetChildren -> the (bus, path) references, in order. libdbus semantics
// (probed): init positions at the CONTAINER; recurse steps to the first
// ELEMENT — reading a struct's members means recursing INTO the struct.
bool get_children(DBusConnection* conn, const std::string& dest,
                  const std::string& path,
                  std::vector<std::pair<std::string, std::string>>& out) {
    DBusMessage* reply = call_method(
        conn, dest, path, "org.a11y.atspi.Accessible", "GetChildren");
    if (!reply) return false;
    DBusMessageIter arr;
    if (dbus_message_iter_init(reply, &arr)) {
        DBusMessageIter st;
        dbus_message_iter_recurse(&arr, &st); // st at the first struct element
        do {
            DBusMessageIter member;
            dbus_message_iter_recurse(&st, &member); // member at the struct's first field
            const char* bus = nullptr;
            dbus_message_iter_get_basic(&member, &bus);
            dbus_message_iter_next(&member); // the object path field
            const char* child = nullptr;
            dbus_message_iter_get_basic(&member, &child);
            out.emplace_back(bus ? bus : "", child ? child : "");
        } while (dbus_message_iter_next(&st)); // next struct element
    }
    dbus_message_unref(reply);
    return true;
}

bool get_name(DBusConnection* conn, const std::string& dest,
              const std::string& path, std::string& out) {
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* msg = dbus_message_new_method_call(
        dest.c_str(), path.c_str(), "org.freedesktop.DBus.Properties", "Get");
    const char* iface = "org.a11y.atspi.Accessible";
    const char* prop = "Name";
    dbus_message_append_args(msg, DBUS_TYPE_STRING, &iface, DBUS_TYPE_STRING,
                             &prop, DBUS_TYPE_INVALID);
    DBusMessage* reply =
        dbus_connection_send_with_reply_and_block(conn, msg, 5000, &err);
    dbus_message_unref(msg);
    bool ok = false;
    if (reply && !dbus_error_is_set(&err)) {
        DBusMessageIter var;
        DBusMessageIter inner;
        if (dbus_message_iter_init(reply, &var)) {
            dbus_message_iter_recurse(&var, &inner);
            const char* s = nullptr;
            dbus_message_iter_get_basic(&inner, &s);
            if (s) {
                out = s;
                ok = true;
            }
        }
    }
    if (dbus_error_is_set(&err)) dbus_error_free(&err);
    if (reply) dbus_message_unref(reply);
    return ok;
}

} // namespace

int main() {
    // The tree: root -> textbox("Email", editable) + button("Submit",
    // disabled) + list -> listitem("First").
    auto root = std::make_shared<diesel::Component>();
    auto field = std::make_shared<diesel::Component>();
    field->set_role("textbox");
    field->set_label("Email");
    field->set_state("editable", true);
    auto button = std::make_shared<diesel::Component>();
    button->set_role("button");
    button->set_label("Submit");
    button->set_state("disabled", true);
    auto list = std::make_shared<diesel::Component>();
    list->set_role("list");
    auto item = std::make_shared<diesel::Component>();
    item->set_role("listitem");
    item->set_label("First");
    list->add_child(item);
    root->add_child(field);
    root->add_child(button);
    root->add_child(list);

    diesel::AtSpiBridge bridge;
    if (!bridge.start(*root, "diesel-test")) {
        if (a11y_address().empty()) {
            std::printf("test_d5e_atspi: SKIP (no a11y bus reachable)\n");
            return 0;
        }
        std::fprintf(stderr,
                     "FAIL: the a11y bus is up but the bridge failed to "
                     "register\n");
        return 1;
    }

    // The bridge's connection is served by a thread (the screen reader's
    // queries arrive asynchronously; the main thread does the asserting).
    std::atomic<bool> serving{true};
    std::thread serve([&bridge, &serving] {
        while (serving.load()) {
            bridge.dispatch(20);
        }
    });

    int failures = 0;
    std::string addr = a11y_address();
    DBusError err;
    dbus_error_init(&err);
    // open_private — dbus_connection_open returns a connection that close()
    // refuses (the shared-check aborts; probed on libdbus 1.16.4). And
    // REGISTER (Hello): open_private authenticates but does not send Hello —
    // without it the daemon routes nothing from this connection.
    DBusConnection* test_conn = dbus_connection_open_private(addr.c_str(), &err);
    if (test_conn && !dbus_error_is_set(&err)) {
        dbus_bus_register(test_conn, &err);
    }
    if (!test_conn || dbus_error_is_set(&err)) {
        std::fprintf(stderr, "FAIL: could not open the a11y bus for queries\n");
        if (dbus_error_is_set(&err)) dbus_error_free(&err);
        ++failures;
    }

    if (test_conn) {
        // The APPLICATION root: role 75.
        uint32_t role = 0;
        if (!get_role(test_conn, bridge.bus_name(), bridge.app_root_path(),
                      role) ||
            role != 75) {
            std::fprintf(stderr,
                         "FAIL: the app root's role is not APPLICATION (75), "
                         "got %u\n",
                         role);
            ++failures;
        }

        // The app root has exactly ONE child: the user's root component.
        std::vector<std::pair<std::string, std::string>> app_children;
        if (!get_children(test_conn, bridge.bus_name(),
                          bridge.app_root_path(), app_children) ||
            app_children.size() != 1) {
            std::fprintf(stderr,
                         "FAIL: the app root must wrap the user tree (got %zu "
                         "children)\n",
                         app_children.size());
            ++failures;
        } else {
            const std::string& user_bus = app_children[0].first;
            const std::string& user_path = app_children[0].second;

            // The user root has the three top-level components, in document
            // order.
            std::vector<std::pair<std::string, std::string>> kids;
            if (!get_children(test_conn, user_bus, user_path, kids) ||
                kids.size() != 3) {
                std::fprintf(stderr,
                             "FAIL: the user root must carry 3 children (got "
                             "%zu)\n",
                             kids.size());
                ++failures;
            } else {
                // textbox -> AT-SPI TEXT (61), Name "Email", states include
                // EDITABLE (7) and ENABLED (8).
                uint32_t r = 0;
                get_role(test_conn, user_bus, kids[0].second, r);
                std::vector<uint32_t> states;
                get_states(test_conn, user_bus, kids[0].second, states);
                bool editable = false;
                bool enabled = false;
                for (uint32_t s : states) {
                    if (s == 7) editable = true;
                    if (s == 8) enabled = true;
                }
                std::string name;
                get_name(test_conn, user_bus, kids[0].second, name);
                if (r != 61 || name != "Email" || !editable || !enabled) {
                    std::fprintf(stderr,
                                 "FAIL: the textbox node is wrong (role=%u "
                                 "name='%s' editable=%d enabled=%d)\n",
                                 r, name.c_str(), static_cast<int>(editable),
                                 static_cast<int>(enabled));
                    ++failures;
                }

                // button -> AT-SPI BUTTON (43), states LACK ENABLED (disabled).
                r = 0;
                states.clear();
                get_role(test_conn, user_bus, kids[1].second, r);
                get_states(test_conn, user_bus, kids[1].second, states);
                enabled = false;
                for (uint32_t s : states) {
                    if (s == 8) enabled = true;
                }
                if (r != 43 || enabled) {
                    std::fprintf(stderr,
                                 "FAIL: the disabled button is wrong (role=%u "
                                 "enabled=%d — must lack ENABLED)\n",
                                 r, static_cast<int>(enabled));
                    ++failures;
                }

                // list -> AT-SPI LIST (31); its listitem child -> LIST_ITEM
                // (32), Name "First".
                r = 0;
                get_role(test_conn, user_bus, kids[2].second, r);
                std::vector<std::pair<std::string, std::string>> items;
                get_children(test_conn, user_bus, kids[2].second, items);
                uint32_t ir = 0;
                std::string iname;
                if (!items.empty()) {
                    get_role(test_conn, user_bus, items[0].second, ir);
                    get_name(test_conn, user_bus, items[0].second, iname);
                }
                if (r != 31 || items.size() != 1 || ir != 32 ||
                    iname != "First") {
                    std::fprintf(stderr,
                                 "FAIL: the list/listitem nodes are wrong "
                                 "(role=%u items=%zu item_role=%u "
                                 "item_name='%s')\n",
                                 r, items.size(), ir, iname.c_str());
                    ++failures;
                }
            }
        }

        dbus_connection_close(test_conn);
        dbus_connection_unref(test_conn);
    }

    serving = false;
    serve.join();
    bridge.stop();

    if (failures == 0) {
        std::printf("test_d5e_atspi: PASS (the ARIA tree is exposed to the "
                    "a11y bus — Socket.Embed registered it; a second "
                    "connection queried the roles, names, and states back)\n");
    }
    return failures == 0 ? 0 : 1;
}
#endif

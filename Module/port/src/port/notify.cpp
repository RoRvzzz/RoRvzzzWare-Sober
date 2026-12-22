#include "port/notify.hpp"

#include <dbus/dbus.h>

#include <atomic>
#include <cstdio>
#include <thread>

namespace sober::port
{
namespace
{
bool AppendString(DBusMessageIter* dict, const char* key, const std::string& value)
{
    DBusMessageIter entry, var;
    const char* v = value.c_str();
    return dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry) &&
           dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key) &&
           dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &var) &&
           dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v) &&
           dbus_message_iter_close_container(&entry, &var) && dbus_message_iter_close_container(dict, &entry);
}

std::string Utf8Clip(const std::string& s, size_t max)
{
    if (s.size() <= max)
        return s;
    size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
        --n; 
    return s.substr(0, n) + "...";
}
} 

bool notify_sync(const std::string& title, const std::string& body, std::string* error)
{
    auto fail = [&](const char* what, DBusError* e) -> bool
    {
        if (error)
        {
            *error = what;
            if (e && dbus_error_is_set(e))
                *error += std::string(": ") + (e->message ? e->message : "?");
        }
        if (e && dbus_error_is_set(e))
            dbus_error_free(e);
        return false;
    };

    DBusError e;
    dbus_error_init(&e);
    DBusConnection* c = dbus_bus_get_private(DBUS_BUS_SESSION, &e);
    if (!c)
        return fail("session bus unavailable", &e);
    dbus_connection_set_exit_on_disconnect(c, FALSE);

    bool ok = false;
    DBusMessage* m = dbus_message_new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                  "org.freedesktop.portal.Notification", "AddNotification");
    if (m)
    {
        static std::atomic<unsigned> counter{0};
        char id[48];
        std::snprintf(id, sizeof(id), "orion-%u", counter.fetch_add(1));
        const char* idp = id;
        DBusMessageIter it, dict;
        dbus_message_iter_init_append(m, &it);
        const std::string t = Utf8Clip(title.empty() ? std::string("RoRvzzz-Ware") : title, 200);
        const std::string b = Utf8Clip(body, 2000);
        const bool built = dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &idp) &&
                           dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict) &&
                           AppendString(&dict, "title", t) && AppendString(&dict, "body", b) &&
                           dbus_message_iter_close_container(&it, &dict);
        if (!built)
            fail("message build failed", nullptr);
        else if (DBusMessage* r = dbus_connection_send_with_reply_and_block(c, m, 5000, &e))
        {
            dbus_message_unref(r);
            ok = true;
        }
        else
            fail("AddNotification failed", &e);
        dbus_message_unref(m);
    }
    else
        fail("out of memory", nullptr);
    dbus_connection_close(c);
    dbus_connection_unref(c);
    return ok;
}

void notify_async(std::string title, std::string body)
{
    std::thread([t = std::move(title), b = std::move(body)] { notify_sync(t, b, nullptr); }).detach();
}
} 

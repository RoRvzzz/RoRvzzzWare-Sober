#include "port/file_chooser.hpp"

#include <dbus/dbus.h>
#include <sys/random.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace sober::port
{
namespace
{
constexpr const char* kPortalBus = "org.freedesktop.portal.Desktop";
constexpr const char* kPortalPath = "/org/freedesktop/portal/desktop";
constexpr const char* kChooserIface = "org.freedesktop.portal.FileChooser";
constexpr const char* kRequestIface = "org.freedesktop.portal.Request";

struct Conn
{
    DBusConnection* c = nullptr;
    ~Conn()
    {
        if (c)
        {
            dbus_connection_close(c);
            dbus_connection_unref(c);
        }
    }
};

struct Msg
{
    DBusMessage* m = nullptr;
    explicit Msg(DBusMessage* msg = nullptr) : m(msg) {}
    ~Msg()
    {
        if (m)
            dbus_message_unref(m);
    }
    Msg(const Msg&) = delete;
    Msg& operator=(const Msg&) = delete;
};

std::string ErrText(DBusError& e, const char* what)
{
    std::string s = what;
    if (dbus_error_is_set(&e))
    {
        s += ": ";
        s += e.message ? e.message : (e.name ? e.name : "?");
        dbus_error_free(&e);
    }
    return s;
}

bool AppendBasicEntry(DBusMessageIter* dict, const char* key, int type, const void* value)
{
    const char sig[2] = {static_cast<char>(type), 0};
    DBusMessageIter entry, var;
    if (!dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry))
        return false;
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, sig, &var);
    dbus_message_iter_append_basic(&var, type, value);
    dbus_message_iter_close_container(&entry, &var);
    return dbus_message_iter_close_container(dict, &entry);
}

bool AppendString(DBusMessageIter* dict, const char* key, const std::string& v)
{
    const char* s = v.c_str();
    return AppendBasicEntry(dict, key, DBUS_TYPE_STRING, &s);
}

bool AppendBool(DBusMessageIter* dict, const char* key, bool v)
{
    const dbus_bool_t b = v ? TRUE : FALSE;
    return AppendBasicEntry(dict, key, DBUS_TYPE_BOOLEAN, &b);
}

bool AppendBytes(DBusMessageIter* dict, const char* key, const std::string& v)
{
    DBusMessageIter entry, var, arr;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "ay", &var);
    dbus_message_iter_open_container(&var, DBUS_TYPE_ARRAY, "y", &arr);
    const char* data = v.c_str();
    const int len = static_cast<int>(v.size() + 1);
    dbus_message_iter_append_fixed_array(&arr, DBUS_TYPE_BYTE, &data, len);
    dbus_message_iter_close_container(&var, &arr);
    dbus_message_iter_close_container(&entry, &var);
    return dbus_message_iter_close_container(dict, &entry);
}

bool AppendFilters(DBusMessageIter* dict, const std::vector<ChooserFilter>& filters)
{
    const char* key = "filters";
    DBusMessageIter entry, var, list;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a(sa(us))", &var);
    dbus_message_iter_open_container(&var, DBUS_TYPE_ARRAY, "(sa(us))", &list);
    for (const auto& f : filters)
    {
        DBusMessageIter st, pats;
        dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, nullptr, &st);
        const char* label = f.label.c_str();
        dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &label);
        dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "(us)", &pats);
        for (const auto& g : f.globs)
        {
            DBusMessageIter p;
            dbus_message_iter_open_container(&pats, DBUS_TYPE_STRUCT, nullptr, &p);
            const dbus_uint32_t kind = 0;
            const char* glob = g.c_str();
            dbus_message_iter_append_basic(&p, DBUS_TYPE_UINT32, &kind);
            dbus_message_iter_append_basic(&p, DBUS_TYPE_STRING, &glob);
            dbus_message_iter_close_container(&pats, &p);
        }
        dbus_message_iter_close_container(&st, &pats);
        dbus_message_iter_close_container(&list, &st);
    }
    dbus_message_iter_close_container(&var, &list);
    dbus_message_iter_close_container(&entry, &var);
    return dbus_message_iter_close_container(dict, &entry);
}

void ParseResponse(DBusMessage* msg, dbus_uint32_t& code, std::vector<std::string>& uris)
{
    DBusMessageIter it;
    code = 2;
    if (!dbus_message_iter_init(msg, &it) || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_UINT32)
        return;
    dbus_message_iter_get_basic(&it, &code);
    if (!dbus_message_iter_next(&it) || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY)
        return;
    DBusMessageIter dict;
    dbus_message_iter_recurse(&it, &dict);
    while (dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY)
    {
        DBusMessageIter entry;
        dbus_message_iter_recurse(&dict, &entry);
        const char* key = nullptr;
        if (dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_STRING)
            dbus_message_iter_get_basic(&entry, &key);
        if (key && std::strcmp(key, "uris") == 0 && dbus_message_iter_next(&entry) &&
            dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_VARIANT)
        {
            DBusMessageIter var, arr;
            dbus_message_iter_recurse(&entry, &var);
            if (dbus_message_iter_get_arg_type(&var) == DBUS_TYPE_ARRAY)
            {
                dbus_message_iter_recurse(&var, &arr);
                while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_STRING)
                {
                    const char* u = nullptr;
                    dbus_message_iter_get_basic(&arr, &u);
                    if (u)
                        uris.emplace_back(u);
                    dbus_message_iter_next(&arr);
                }
            }
        }
        dbus_message_iter_next(&dict);
    }
}

std::string MatchRule(const std::string& path)
{
    return "type='signal',interface='" + std::string(kRequestIface) + "',member='Response',path='" + path + "'";
}

int HexVal(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
} 

std::string file_uri_to_path(const std::string& uri)
{
    std::string rest;
    if (uri.rfind("file:///", 0) == 0)
        rest = uri.substr(7);
    else if (uri.rfind("file://localhost/", 0) == 0)
        rest = uri.substr(16);
    else
        return {};
    std::string out;
    out.reserve(rest.size());
    for (size_t i = 0; i < rest.size(); ++i)
    {
        if (rest[i] == '%' && i + 2 < rest.size())
        {
            const int hi = HexVal(rest[i + 1]), lo = HexVal(rest[i + 2]);
            if (hi >= 0 && lo >= 0)
            {
                out.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        out.push_back(rest[i]);
    }
    return out;
}

std::vector<ChooserFilter> filters_from_win32(const std::string& winFilter)
{
    std::vector<ChooserFilter> out;
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i < winFilter.size(); ++i)
    {
        if (winFilter[i] == '\0')
        {
            parts.push_back(winFilter.substr(start, i - start));
            start = i + 1;
        }
    }
    if (start < winFilter.size())
        parts.push_back(winFilter.substr(start));
    for (size_t i = 0; i + 1 < parts.size(); i += 2)
    {
        if (parts[i].empty() && parts[i + 1].empty())
            break;
        ChooserFilter f;
        f.label = parts[i].empty() ? parts[i + 1] : parts[i];
        size_t s = 0;
        const std::string& pat = parts[i + 1];
        while (s <= pat.size())
        {
            size_t e = pat.find(';', s);
            if (e == std::string::npos)
                e = pat.size();
            std::string g = pat.substr(s, e - s);
            while (!g.empty() && g.front() == ' ')
                g.erase(g.begin());
            if (g == "*.*")
                g = "*";
            if (!g.empty())
                f.globs.push_back(g);
            s = e + 1;
        }
        if (!f.globs.empty())
            out.push_back(std::move(f));
    }
    return out;
}

ChooserResult choose_files(const ChooserRequest& req, std::vector<std::string>& paths, std::string& error)
{
    paths.clear();
    static std::once_flag threadsOnce;
    std::call_once(threadsOnce, [] { dbus_threads_init_default(); });

    DBusError err;
    dbus_error_init(&err);
    Conn conn;
    
    conn.c = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (!conn.c)
    {
        error = ErrText(err, "session bus unavailable");
        return ChooserResult::Failed;
    }
    dbus_connection_set_exit_on_disconnect(conn.c, FALSE);

    const char* unique = dbus_bus_get_unique_name(conn.c);
    if (!unique || unique[0] != ':')
    {
        error = "session bus gave no unique name";
        return ChooserResult::Failed;
    }
    std::string sender = unique + 1;
    for (char& ch : sender)
        if (ch == '.')
            ch = '_';
    unsigned int rnd = 0;
    if (getrandom(&rnd, sizeof(rnd), 0) != sizeof(rnd))
        rnd = static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count());
    char token[32];
    std::snprintf(token, sizeof(token), "orion%08x", rnd);
    std::string handle = std::string(kPortalPath) + "/request/" + sender + "/" + token;

    
    std::string rule = MatchRule(handle);
    dbus_bus_add_match(conn.c, rule.c_str(), &err);
    if (dbus_error_is_set(&err))
    {
        error = ErrText(err, "AddMatch failed");
        return ChooserResult::Failed;
    }

    const bool save = req.kind == ChooserRequest::Kind::Save;
    Msg call(dbus_message_new_method_call(kPortalBus, kPortalPath, kChooserIface, save ? "SaveFile" : "OpenFile"));
    if (!call.m)
    {
        error = "out of memory";
        return ChooserResult::Failed;
    }
    DBusMessageIter args, dict;
    dbus_message_iter_init_append(call.m, &args);
    const char* parent = "";
    const std::string title = req.title.empty() ? (save ? "Save File" : "Open File") : req.title;
    const char* titleC = title.c_str();
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &parent);
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &titleC);
    dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &dict);
    AppendString(&dict, "handle_token", token);
    AppendBool(&dict, "modal", true);
    if (req.kind == ChooserRequest::Kind::OpenMany)
        AppendBool(&dict, "multiple", true);
    if (req.kind == ChooserRequest::Kind::Folder)
        AppendBool(&dict, "directory", true); 
    if (!req.filters.empty() && req.kind != ChooserRequest::Kind::Folder)
        AppendFilters(&dict, req.filters);
    if (save && !req.currentName.empty())
        AppendString(&dict, "current_name", req.currentName);
    if (!req.currentFolder.empty() && req.currentFolder[0] == '/')
        AppendBytes(&dict, "current_folder", req.currentFolder);
    dbus_message_iter_close_container(&args, &dict);

    Msg reply(dbus_connection_send_with_reply_and_block(conn.c, call.m, 10000, &err));
    if (!reply.m)
    {
        error = ErrText(err, "FileChooser call failed");
        return ChooserResult::Failed;
    }
    const char* returned = nullptr;
    if (dbus_message_get_args(reply.m, &err, DBUS_TYPE_OBJECT_PATH, &returned, DBUS_TYPE_INVALID) && returned &&
        handle != returned)
    {
        
        dbus_bus_remove_match(conn.c, rule.c_str(), nullptr);
        handle = returned;
        rule = MatchRule(handle);
        dbus_bus_add_match(conn.c, rule.c_str(), nullptr);
    }
    if (dbus_error_is_set(&err))
        dbus_error_free(&err);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(req.timeoutSeconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (!dbus_connection_read_write(conn.c, 250))
        {
            error = "session bus disconnected";
            return ChooserResult::Failed;
        }
        while (DBusMessage* raw = dbus_connection_pop_message(conn.c))
        {
            Msg msg(raw);
            const char* path = dbus_message_get_path(raw);
            if (!dbus_message_is_signal(raw, kRequestIface, "Response") || !path || handle != path)
                continue;
            dbus_uint32_t code = 2;
            std::vector<std::string> uris;
            ParseResponse(raw, code, uris);
            if (code == 1)
                return ChooserResult::Cancelled;
            if (code != 0)
            {
                error = "portal ended the request (response " + std::to_string(code) + ")";
                return ChooserResult::Failed;
            }
            for (const auto& u : uris)
            {
                std::string p = file_uri_to_path(u);
                if (!p.empty())
                    paths.push_back(std::move(p));
            }
            if (paths.empty())
            {
                error = "portal returned no local file";
                return ChooserResult::Failed;
            }
            return ChooserResult::Picked;
        }
    }

    
    Msg close(dbus_message_new_method_call(kPortalBus, handle.c_str(), kRequestIface, "Close"));
    if (close.m)
    {
        dbus_connection_send(conn.c, close.m, nullptr);
        dbus_connection_flush(conn.c);
    }
    error = "file dialog timed out";
    return ChooserResult::Failed;
}
} 

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's unit text, its file, its enabling and start through the user manager, and logind's
// linger with its record in state.ini.

#include "project/guard_install.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>

#include "core/last_tabs.h"
#include "core/settings_file.h"
#include "project/folder_read.h"
#include "project/folder_write.h"
#include "project/guard_client.h"
#include "project/guard_protocol.h"

namespace madder {

namespace {

constexpr const char* kLogindName = "org.freedesktop.login1";
constexpr const char* kLogindPath = "/org/freedesktop/login1";
constexpr const char* kLogindManager = "org.freedesktop.login1.Manager";
constexpr const char* kLogindUser = "org.freedesktop.login1.User";

// A unit file read back is far smaller than this.
constexpr std::size_t kUnitFileLimit = 64 * 1024;

// The unit, around the program's path, which it names twice. ExecCondition makes systemd skip a
// start, and not repeat it, once the program has gone (a deleted .tar.gz folder): it runs at every
// start, while a Condition...= of [Unit] is not looked at again at the automatic ones of
// Restart=always, which looped every second (S3a-1). Its ":" switches variables off, so that a "$"
// in the path is read there as it is in ExecStart's program.
constexpr const char* kUnitBefore = "[Unit]\n"
                                    "Description=Madder's guard of encrypted projects\n"
                                    "StartLimitIntervalSec=0\n"
                                    "\n"
                                    "[Service]\n"
                                    "ExecCondition=:/usr/bin/test -x \"";
constexpr const char* kUnitBetween = "\"\n"
                                     "ExecStart=\"";
constexpr const char* kUnitAfter = "\"\n"
                                   "Restart=always\n"
                                   "RestartSec=1\n"
                                   "\n"
                                   "[Install]\n"
                                   "WantedBy=default.target\n";

Status failed(const char* what, const std::string& reason) {
    return Status::err(Error{std::string("Could not ") + what + " Madder's guard: " + reason});
}

// "Could not WHAT PATH: the system's reason" for the errno of a failed call.
std::string system_reason(const char* what, const std::string& path) {
    return std::string("Could not ") + what + " " + path + ": " + std::strerror(errno);
}

// logind's error for a uid with no User object (no session and no linger).
constexpr const char* kLogindNoSuchUser = "org.freedesktop.login1.NoSuchUser";

// Calls `method` of `interface` on logind's `path` and waits for an answer of `reply_type`. The
// answer, or null with its REASON in `reason` (and its D-Bus error's name in `name`, if given).
GVariant* logind_call(const GuardInstallBuses& buses, const char* path, const char* interface,
                      const char* method, GVariant* parameters, const char* reply_type,
                      std::string& reason, std::string* name = nullptr) {
    if (buses.system == nullptr) {
        g_variant_unref(g_variant_ref_sink(parameters));
        reason = kNoLogindReason;
        return nullptr;
    }
    g_autoptr(GError) error = nullptr;
    GVariant* answer = g_dbus_connection_call_sync(
        buses.system, kLogindName, path, interface, method, parameters, G_VARIANT_TYPE(reply_type),
        G_DBUS_CALL_FLAGS_NONE, buses.timeout_ms, nullptr, &error);
    if (answer == nullptr) {
        g_autofree char* remote = g_dbus_error_get_remote_error(error);
        if (name != nullptr && remote != nullptr) {
            *name = remote;
        }
        reason =
            bus_failure_reason(error, "logind", method, kNoLogindReason, kLogindTimedOutReason);
    }
    return answer;
}

// The Linger property of the person's logind User.
Result<bool> linger_of(const GuardInstallBuses& buses, uid_t uid) {
    std::string reason;
    std::string name;
    g_autoptr(GVariant) user = logind_call(buses, kLogindPath, kLogindManager, "GetUser",
                                           g_variant_new("(u)", uid), "(o)", reason, &name);
    if (user == nullptr) {
        return name == kLogindNoSuchUser ? Result<bool>::ok(false)
                                         : Result<bool>::err(Error{reason});
    }
    const char* path = nullptr;
    g_variant_get(user, "(&o)", &path);
    g_autoptr(GVariant) answer =
        logind_call(buses, path, "org.freedesktop.DBus.Properties", "Get",
                    g_variant_new("(ss)", kLogindUser, "Linger"), "(v)", reason);
    if (answer == nullptr) {
        return Result<bool>::err(Error{reason});
    }
    g_autoptr(GVariant) linger = nullptr;
    g_variant_get(answer, "(v)", &linger);
    if (!g_variant_is_of_type(linger, G_VARIANT_TYPE_BOOLEAN)) {
        return Result<bool>::err(Error{"logind's Linger is not a boolean"});
    }
    return Result<bool>::ok(g_variant_get_boolean(linger) != FALSE);
}

Status set_linger(const GuardInstallBuses& buses, uid_t uid, bool linger) {
    std::string reason;
    g_autoptr(GVariant) answer =
        logind_call(buses, kLogindPath, kLogindManager, "SetUserLinger",
                    g_variant_new("(ubb)", uid, linger, FALSE), "()", reason);
    return answer != nullptr ? ok_status() : Status::err(Error{reason});
}

bool linger_is_ours(const std::string& state_path) {
    vermilion::SettingsFile state(state_path);
    state.load();
    return state.get_string(kGuardLingerGroup, kGuardLingerKey, "") == kGuardLingerOurs;
}

// SettingsFile cannot take a key out, so a cleared record is an empty value.
Status record_linger(const std::string& state_path, bool ours) {
    vermilion::SettingsFile state(state_path);
    state.load();
    state.set_string(kGuardLingerGroup, kGuardLingerKey, ours ? kGuardLingerOurs : "");
    return state.save();
}

// Whether `path` is a regular file this process may run.
bool can_run(const std::string& path) {
    struct stat status {};
    return ::stat(path.c_str(), &status) == 0 && S_ISREG(status.st_mode) &&
           ::access(path.c_str(), X_OK) == 0;
}

// Whether the guard answers Ping on `user_bus` within `wait_ms`, asked again every 100 ms.
bool guard_answers(GDBusConnection* user_bus, int wait_ms) {
    const gint64 end = g_get_monotonic_time() + gint64{wait_ms} * 1000;
    for (;;) {
        const gint64 left_ms = (end - g_get_monotonic_time()) / 1000;
        if (left_ms <= 0) {
            return false;
        }
        g_autoptr(GVariant) answer = g_dbus_connection_call_sync(
            user_bus, kGuardBusName, kGuardObjectPath, kGuardInterface, "Ping", nullptr,
            G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NO_AUTO_START,
            static_cast<int>(std::min<gint64>(left_ms, 1000)), nullptr, nullptr);
        if (answer != nullptr) {
            return true;
        }
        g_usleep(100 * 1000);
    }
}

// The install's lock, taken; none when `places` names no lock file.
std::unique_ptr<GuardInstallLock> lock_for(const GuardInstallPlaces& places) {
    return places.lock_path.empty()
               ? nullptr
               : std::make_unique<GuardInstallLock>(places.lock_path, places.lock_wait_ms);
}

std::string unit_path(const GuardInstallPlaces& places) {
    return places.unit_folder + "/" + kGuardUnitName;
}

// Whether a unit file is in places.unit_folder with a text other than `text`.
bool unit_differs(const GuardInstallPlaces& places, const std::string& text) {
    const GuardFd folder(::open(places.unit_folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder.get() < 0) {
        return false;
    }
    const FolderBytes unit =
        read_folder_file(folder.get(), kGuardUnitName, unit_path(places), kUnitFileLimit);
    return unit.state == FolderRead::Read && unit.bytes != text;
}

// Writes `text` as the guard's unit in places.unit_folder, mode 0644.
Status write_unit(const GuardInstallPlaces& places, const std::string& text) {
    const std::string path = unit_path(places);
    g_autofree char* parent = g_path_get_dirname(places.unit_folder.c_str());
    if (g_mkdir_with_parents(parent, 0700) != 0 ||
        (::mkdir(places.unit_folder.c_str(), 0755) != 0 && errno != EEXIST)) {
        return Status::err(Error{system_reason("make", places.unit_folder)});
    }
    const GuardFd folder(::open(places.unit_folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder.get() < 0) {
        return Status::err(Error{system_reason("open", places.unit_folder)});
    }
    const Status written =
        write_folder_file(folder.get(), kGuardUnitName, path, text, FolderWrite::Personal);
    if (!written) {
        return written;
    }
    const GuardFd unit(::openat(folder.get(), kGuardUnitName, O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (unit.get() < 0 || ::fchmod(unit.get(), 0644) != 0) {
        return Status::err(Error{system_reason("change the mode of", path)});
    }
    return ok_status();
}

// Removes the unit file in places.unit_folder when guard_unit_text() wrote it. Anything else at
// its name (a unit the person changed, a link, a folder) stays.
Status remove_our_unit(const GuardInstallPlaces& places) {
    const std::string path = unit_path(places);
    const GuardFd folder(::open(places.unit_folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder.get() < 0) {
        return errno == ENOENT ? ok_status() : Status::err(Error{system_reason("open", path)});
    }
    const FolderBytes unit = read_folder_file(folder.get(), kGuardUnitName, path, kUnitFileLimit);
    if (unit.state != FolderRead::Read || !is_guard_unit_text(unit.bytes)) {
        return ok_status();
    }
    if (::unlinkat(folder.get(), kGuardUnitName, 0) != 0 && errno != ENOENT) {
        return Status::err(Error{system_reason("remove", path)});
    }
    return ok_status();
}

} // namespace

GuardInstallPlaces guard_install_places(const std::string& guard_program) {
    GuardInstallPlaces places;
    places.unit_folder = std::string(g_get_home_dir()) + "/.local/share/systemd/user";
    places.guard_program = guard_program;
    places.state_path = vermilion::default_state_path();
    places.uid = ::getuid();
    places.lock_path = guard_install_lock_path();
    return places;
}

Result<std::string> guard_unit_text(const std::string& guard_program) {
    // systemd drops a condition's last space and ignores a condition with a ".." part.
    if (guard_program.empty() || guard_program.front() != '/' || guard_program.back() == '/' ||
        guard_program.back() == ' ' || (guard_program + "/").find("/../") != std::string::npos ||
        !g_utf8_validate_len(guard_program.data(), guard_program.size(), nullptr)) {
        return Result<std::string>::err(Error{kGuardPathReason});
    }
    std::string escaped;
    for (const char c : guard_program) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7f || c == '"' || c == '\'' || c == '\\') {
            return Result<std::string>::err(Error{kGuardPathReason});
        }
        escaped += c == '%' ? std::string("%%") : std::string(1, c);
    }
    return Result<std::string>::ok(kUnitBefore + escaped + kUnitBetween + escaped + kUnitAfter);
}

bool is_guard_unit_text(const std::string& text) {
    // The program is read from the condition's line, up to its closing quote (no path it writes
    // holds one); the whole text is then written again.
    const std::string before = kUnitBefore;
    const std::size_t end = text.find('"', before.size());
    if (text.compare(0, before.size(), before) != 0 || end == std::string::npos) {
        return false;
    }
    std::string program;
    for (std::size_t i = before.size(); i < end; ++i) {
        if (text[i] == '%' && (i + 1 == end || text[++i] != '%')) {
            return false;
        }
        program += text[i];
    }
    const Result<std::string> again = guard_unit_text(program);
    return again && again.value() == text;
}

bool is_on_a_mounted_drive(const std::string& path, const std::string& user) {
    g_autofree char* canonical = g_canonicalize_filename(path.c_str(), "/");
    const std::string text = canonical;
    for (const std::string& base : {"/media/" + user + "/", "/run/media/" + user + "/"}) {
        if (!user.empty() && text.compare(0, base.size(), base) == 0 && text.size() > base.size()) {
            return true;
        }
    }
    return false;
}

GuardStart guard_start_after(const Status& ping) {
    return !ping && ping.error().message == kGuardVersionReason ? GuardStart::Restart
                                                                : GuardStart::IfStopped;
}

Status install_guard(const GuardInstallBuses& buses, const GuardInstallPlaces& places,
                     GuardStart start) {
    const std::unique_ptr<GuardInstallLock> lock = lock_for(places);
    if (lock && !lock->held()) {
        return failed("start", kGuardInstallBusyReason);
    }
    if (g_file_test(places.packaged_unit.c_str(), G_FILE_TEST_EXISTS)) {
        const Status removed = remove_our_unit(places); // a stale one of ours would shadow it
        if (!removed) {
            return failed("start", removed.error().message);
        }
    } else {
        const Result<std::string> text = guard_unit_text(places.guard_program);
        if (text && !can_run(places.guard_program)) {
            return failed("start", kGuardProgramReason);
        }
        g_autofree char* real = text ? ::realpath(places.guard_program.c_str(), nullptr) : nullptr;
        if (real != nullptr && is_on_a_mounted_drive(real, g_get_user_name())) {
            return failed("start", kGuardProgramOnADriveReason);
        }
        if (text && unit_differs(places, text.value())) {
            start = GuardStart::Restart;
        }
        const Status written = text ? write_unit(places, text.value()) : Status::err(text.error());
        if (!written) {
            return failed("start", written.error().message);
        }
    }
    const SystemdUser systemd(buses.user, buses.timeout_ms);
    Status done = systemd.reload();
    if (done) {
        done = systemd.enable_unit_files({kGuardUnitName});
    }
    if (done) {
        done = systemd.reload();
    }
    if (done) {
        done = start == GuardStart::Restart ? systemd.restart_unit(kGuardUnitName)
                                            : systemd.start_unit(kGuardUnitName);
    }
    if (done && !guard_answers(buses.user, buses.guard_wait_ms)) {
        done = Status::err(Error{kGuardSilentReason});
    }
    if (!done) {
        return failed("start", done.error().message);
    }
    const Result<bool> linger = linger_of(buses, places.uid);
    if (!linger) {
        return failed("start", linger.error().message);
    }
    if (!linger.value()) {
        // The record first, so a linger turned on is never left without it. A refused call left
        // linger off and clears it; a late one may still be done by logind, so it counts as on.
        done = record_linger(places.state_path, true);
        if (done) {
            done = set_linger(buses, places.uid, true);
            if (!done && done.error().message != kLogindTimedOutReason) {
                (void)record_linger(places.state_path, false);
            }
        }
        if (!done) {
            return failed("start", done.error().message);
        }
    }
    return ok_status();
}

Status uninstall_guard(const GuardInstallBuses& buses, const GuardInstallPlaces& places) {
    const std::unique_ptr<GuardInstallLock> lock = lock_for(places);
    if (lock && !lock->held()) {
        return failed("stop", kGuardInstallBusyReason);
    }
    const SystemdUser systemd(buses.user, buses.timeout_ms);
    Status done = systemd.stop_unit(kGuardUnitName);
    if (done) {
        done = systemd.disable_unit_files({kGuardUnitName});
    }
    if (done) {
        done = remove_our_unit(places);
    }
    if (done) {
        done = systemd.reload();
    }
    if (done && linger_is_ours(places.state_path)) {
        done = set_linger(buses, places.uid, false);
        if (done) {
            done = record_linger(places.state_path, false);
        }
    }
    return done ? ok_status() : failed("stop", done.error().message);
}

} // namespace madder

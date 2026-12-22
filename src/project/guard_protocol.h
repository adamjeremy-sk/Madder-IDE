// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the IDE and Vermilion's guard of encrypted projects say to each other on the session bus:
// the names, the interface, and each message built and checked as it arrives.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"

typedef struct _GVariant GVariant;
typedef struct _GUnixFDList GUnixFDList;

namespace vermilion {

// The guard's bus name, its object and its interface on the person's session bus.
inline constexpr const char* kGuardBusName = "io.github.adamjeremy_sk.VermilionGuard";
inline constexpr const char* kGuardObjectPath = "/io/github/adamjeremy_sk/VermilionGuard";
inline constexpr const char* kGuardInterface = "io.github.adamjeremy_sk.VermilionGuard1";

// The D-Bus error the guard answers a call with when it refuses it; its message says why.
inline constexpr const char* kGuardRefusedError =
    "io.github.adamjeremy_sk.VermilionGuard1.Error.Refused";

// The version of these messages, which Ping answers. The IDE works only with a guard of its own.
inline constexpr std::uint32_t kGuardProtocolVersion = 1;

// The interface as D-Bus introspection XML, which the guard exports; GDBus checks calls by it.
extern const char* const kGuardIntrospection;

// The most bytes of a path (without a NUL), of any other text, and of the IDE's memory maps.
inline constexpr std::size_t kGuardPathLimit = 4096;
inline constexpr std::size_t kGuardTextLimit = 256;
inline constexpr std::size_t kGuardMapsLimit = 1024 * 1024;
// The most entries an a{sv} of a call may hold (Register's has 12 keys, a container's 9), and the
// largest call's arguments (the maps and room for the rest): both refused before anything is
// looked up, so a hostile message costs the guard's main loop next to nothing.
inline constexpr std::size_t kGuardDictionaryEntries = 64;
inline constexpr std::size_t kGuardArgumentsLimit = kGuardMapsLimit + 64 * 1024;

// `text` made fit for a message: valid UTF-8 (each byte that is not, a NUL too, becomes U+FFFD,
// as g_utf8_make_valid() does), then cut to kGuardTextLimit bytes at a character's start. A
// program's name (comm) can be any bytes; every text the guard sends goes through this.
std::string guard_text(std::string_view text);

// Whether `text` is valid UTF-8 of at most kGuardTextLimit bytes, with no NUL.
bool is_guard_text(std::string_view text);

// A descriptor received in a message, closed when the object goes or another is moved onto it.
// Not copyable.
class GuardFd {
public:
    GuardFd() = default;
    explicit GuardFd(int fd) : fd_(fd) {}
    GuardFd(GuardFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    GuardFd& operator=(GuardFd&& other) noexcept;
    GuardFd(const GuardFd&) = delete;
    GuardFd& operator=(const GuardFd&) = delete;
    ~GuardFd() { reset(); }

    int get() const { return fd_; } // -1 when there is none
    void reset();                   // closes it now

private:
    int fd_ = -1;
};

// What the IDE tells the guard of itself when it registers. The texts are what its environment
// holds (empty when unset), made fit by guard_text() when the message is built.
struct GuardIde {
    std::uint32_t pid = 0;       // not 0
    std::string version;         // the IDE's own version, core's version()
    std::string display;         // DISPLAY
    std::string wayland_display; // WAYLAND_DISPLAY
    std::string session_type;    // XDG_SESSION_TYPE
    std::string desktop;         // XDG_CURRENT_DESKTOP
    // The IDE was started with its option for KDE's idle notice (M3.3): on KDE's Wayland session
    // the guard then uses KWin's notice too, and locks once the IDE's own input is an hour old.
    // Register's key kde_idle_notice (b) may be left out, which reads as false.
    bool kde_idle_notice = false;
    // The person's folders as the IDE resolves them (g_get_user_config_dir() and the others),
    // absolute paths: a user service's environment can lack the XDG_*_HOME a person set in their
    // session, so the guard reads the settings and the project list, and cleans the traces, here.
    std::string config_dir;
    std::string data_dir;
    std::string cache_dir;
    std::string state_dir;
    // /proc/self/maps as the IDE read it at the registration, at most kGuardMapsLimit bytes: the
    // guard cannot read the maps of an IDE that has turned dumping off.
    std::string maps;
};

// An open container as the IDE tells the guard of it. Paths are their bytes, without a NUL, and
// canonical: no "//", no "." or ".." among their parts, no "/" at the end.
struct GuardContainer {
    std::string file;         // the container file, an absolute path
    std::uint64_t device = 0; // the file's st_dev, to find it again by device and inode
    std::uint64_t inode = 0;  // the file's st_ino
    std::string loop;         // udisks' objects: the loop device,
    std::string cleartext;    // its unlocked device
    std::string filesystem;   // and the file system on it (the same object as udisks has it)
    std::string mount;        // where it is mounted, an absolute path
    std::string digits;       // the eight digits that name the file
    std::string fs_uuid;      // its file system's UUID as udisks gives it, or empty
    // The guard's own mark of this one opening (opening_number()), which no message carries; 0:
    // not known.
    std::uint64_t opening = 0;
};

// The guard's methods, in the order of kGuardIntrospection.
enum class GuardMethod {
    Register,        // (a{sv} ide) -> (s id), the crash pipe and the executable in the fd list
    ContainerOpened, // (s id, a{sv} container)
    ContainerClosed, // (s id, s digits)
    Activity,        // (s id): the IDE had input
    SetWork,         // (s id, b running)
    Answer,          // (s id, u serial): the IDE is ready for the lock LockNow asked for
    Ping,            // () -> (u version)
    Unregister,      // (s id)
};

// A call to the guard. Only the fields of its method are used.
struct GuardCall {
    GuardMethod method = GuardMethod::Ping;
    std::string id; // the registration Register answered; every method but Register and Ping
    GuardIde ide;   // Register
    // Register: the read end of the IDE's crash pipe, and a read-only descriptor of the IDE's own
    // executable, from which the guard reads its build ID and the name map's place. The guard
    // reads the executable at once and closes it: kept, it would make the guard a holder of a
    // drive that the program was started from.
    GuardFd crash_pipe;
    GuardFd executable;
    GuardContainer container; // ContainerOpened
    std::string digits;       // ContainerClosed
    bool running = false;     // SetWork
    std::uint32_t serial = 0; // Answer
};

// Why the guard asks the IDE to get ready for a lock (LockNow's reason).
enum class GuardLockReason { Idle, Sleep, Shutdown, Logout, WorkLimit };

// The reason's word in the message: "idle", "sleep", "shutdown", "logout", "work-limit".
const char* guard_lock_reason_name(GuardLockReason reason);

// The guard's signals, each for the registration its first argument names.
enum class GuardSignalKind {
    Countdown,          // (s id, u seconds, as programs): the lock comes in `seconds`
    CountdownCancelled, // (s id)
    LockNow,            // (s id, s reason, u serial): save the recovery copies, then Answer
    // (s id, s digits, b locked, s message): also of a project this IDE does not have open, when
    // the guard cannot lock it yet and no other IDE is there to tell.
    Locked,
    Cover, // (s id): the screen did not lock: cover the window
};

// A signal of the guard. Only the fields of its kind are used.
struct GuardSignal {
    GuardSignalKind kind = GuardSignalKind::Cover;
    std::string id;
    std::uint32_t seconds = 0;                      // Countdown
    std::vector<std::string> programs;              // Countdown: the programs the lock will end
    GuardLockReason reason = GuardLockReason::Idle; // LockNow
    std::uint32_t serial = 0;                       // LockNow
    std::string digits;                             // Locked
    bool locked = false;                            // Locked: false while the lock is still pending
    std::string message;                            // Locked: why it is not locked yet, or empty
};

// The name of a method or a signal as D-Bus has it ("ContainerOpened").
const char* guard_method_name(GuardMethod method);
const char* guard_signal_name(GuardSignalKind kind);

struct GuardVariantUnref {
    void operator()(GVariant* value) const;
};
// A message's arguments, owned (a reference, never a floating one).
using GuardVariant = std::unique_ptr<GVariant, GuardVariantUnref>;

// Whether `ide` and `container` may go into a message: as the parser below checks them. The error
// reads "Refused the guard's call METHOD: REASON", REASON naming the field, never its bytes.
Status check_guard_ide(const GuardIde& ide);
Status check_guard_container(const GuardContainer& container);

// The arguments of `call` (its fd list is the caller's: the crash pipe's read end first, then the
// executable). Its texts go through guard_text(). The rest must pass the checks above (the IDE
// checks a container before it builds the call): an object path that is not one goes as "/".
GuardVariant guard_call_arguments(const GuardCall& call);

// The arguments of `signal`, its texts through guard_text().
GuardVariant guard_signal_arguments(const GuardSignal& signal);

// The answers to Register and Ping.
GuardVariant guard_register_answer(const std::string& id);
GuardVariant guard_ping_answer();

// The call `method` with `arguments` and the message's `fds` (null when it has none), checked: the
// arguments of the method's type, every text at most kGuardTextLimit bytes (an id not empty), a
// path (a file, a mount point, a folder) not empty, absolute, at most kGuardPathLimit bytes and
// without a NUL (a container's paths canonical too), the maps at most kGuardMapsLimit bytes, a pid
// not 0, digits as a container file's name has them, a file system UUID empty or as
// is_container_uuid() has it. Register carries exactly two descriptors, the first the read end of
// an anonymous pipe (a named FIFO, which could lie on the drive, is refused, and told apart
// without asking its file system); any other method carries none. The descriptors are copies,
// which the result owns: the message keeps and closes its own, a copy that cannot be made (no
// descriptor left) is refused, and nothing is left open on a refusal. Keys of an a{sv} that it
// does not know are passed over. An error reads "Refused the guard's call METHOD: REASON", REASON
// naming what is wrong, never quoting the bytes, or for a method the guard does not have, "Refused
// a call to the guard: it is not one of the guard's methods".
Result<GuardCall> parse_guard_call(std::string_view method, GVariant* arguments, GUnixFDList* fds);

// The signal `name` with `arguments`, checked as parse_guard_call() checks calls, with LockNow's
// reason one of guard_lock_reason_name()'s words. An error reads "Refused the guard's signal
// NAME: REASON", or for a signal the guard does not have, "Refused a signal of the guard: it is
// not one of the guard's signals".
Result<GuardSignal> parse_guard_signal(std::string_view name, GVariant* arguments);

// The id in Register's answer, and the version in Ping's. An error reads "Refused the guard's
// answer to METHOD: REASON".
Result<std::string> parse_register_answer(GVariant* answer);
Result<std::uint32_t> parse_ping_answer(GVariant* answer);

} // namespace vermilion

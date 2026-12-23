// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A fake udisks for the tests: org.freedesktop.UDisks2 on a private bus, served from a
// thread and main context of its own, attaching, unlocking and mounting as udisks does, failing
// when a test asks, and writing down every call.

#pragma once

#include <gio/gio.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "private_bus.h"

namespace fake_udisks {

inline const std::string kBlocks = "/org/freedesktop/UDisks2/block_devices/";
inline const std::string kPassphrase = "the right passphrase, 15+";

// `path` as udisks gives a byte string: followed by its NUL.
inline std::string bytes_of(const std::string& path) {
    return path + std::string(1, '\0');
}

// One call the fake received, in order (property reads and GetManagedObjects are not counted).
struct Call {
    std::string object;          // ".../block_devices/loop0"
    std::string method;          // the interface's last word and the method: "Encrypted.Unlock"
    std::string arguments;       // the parameters as GLib prints them: "('pw', {'k': <true>})"
    bool no_interaction = false; // its options held auth.no_user_interaction = true
    bool interactive = false;    // the message allowed polkit to ask
};

// What the fake does; each test may change it.
struct Script {
    std::vector<std::string> passphrases = {kPassphrase}; // what Unlock accepts
    std::string mount_point; // what Mount gives; empty: /run/media/USER/LABEL, as on 26.04
    std::string cleartext_type = "ext4"; // the IdType of an unlocked device, until Format
    // Whether an unlocked device holds a file system (Filesystem); udisks gives none, and an empty
    // IdType, to random bytes, LVM or swap.
    bool cleartext_file_system = true;
    // How long Unlock works before its cleartext object appears and it answers. Meanwhile other
    // calls are answered, but a Lock of that device waits until the Unlock is done, as udisks'
    // Lock waits for the device's cleanup lock that its Unlock holds (udisks 2.10.1), and is then
    // refused, not done, if its caller has left the bus (pass 3, R-1, on all three releases).
    int unlock_ms = 0;
    // Whether a new loop or cleartext device takes the lowest number that no object has, as the
    // kernel gives them, not one never given before; the DeviceNumber of each is new all the
    // same (it stands in for the kernel's sequence number of the disk).
    bool reuse_numbers = false;
    // How long LoopSetup takes to answer once its loop object has appeared.
    int loop_setup_ms = 0;
};

// The fake. LoopSetup reads the descriptor it is passed (BackingFile is where it leads; it is kept
// open, as the kernel keeps the file, until the loop goes) and makes loopN (Block, Loop,
// Encrypted; SetupByUID the test's uid); Unlock with a passphrase of the script makes dm_2dN
// (Block, Filesystem) over it, a wrong one fails with udisks' own words; Format makes its IdType
// ext4 and its IdUUID the "uuid" option's (empty until then); Mount and Unmount (forced or not)
// set and clear MountPoints; Lock while mounted fails as udisks does; Lock removes the cleartext
// object, Delete the loop. As the lab found on 24.04, 26.04 and 26.10: Delete while unlocked only
// sets Autoclear (the kernel's lazy detach); a loop with Autoclear goes once nothing holds it
// open, at Lock or at once when set while locked, and its object stays with an empty BackingFile,
// refusing Delete (NotAuthorizedCanObtain) and Unlock. Everything else is written down and
// answered. Not copyable.
class FakeUdisks {
public:
    FakeUdisks();
    ~FakeUdisks();
    FakeUdisks(const FakeUdisks&) = delete;
    FakeUdisks& operator=(const FakeUdisks&) = delete;

    // A new connection to the private bus (the caller unrefs it); null if the bus did not start.
    GDBusConnection* connect() const;
    const std::string& address() const { return address_; }

    void set_script(const Script& script);
    // The next call of `method` ("Encrypted.Lock") fails with the D-Bus error `name` and `message`.
    void fail_next(const std::string& method, const std::string& name, const std::string& message);
    // Forgets the failures and jobs asked for so far.
    void forget();
    // A loop device attached by another program, its BackingFile exactly `backing`. Its object.
    std::string add_loop(const std::string& backing);
    // Sets the property `name` of `object`'s interface `interface` ("Loop") to `value` (taken).
    void set_property(const std::string& object, const std::string& interface,
                      const std::string& name, GVariant* value);
    // Runs `job` on the fake's thread the next time `method` is called, before it is answered: a
    // second writer, a rename, anything that happens while udisks works. `job` may call the fake's
    // other functions (they run at once on its thread).
    void before_next(const std::string& method, std::function<void()> job);
    // Runs `job` on the fake's thread the next time the property `name` ("IdUUID") of `object` is
    // read, before it is answered.
    void before_next_read(const std::string& object, const std::string& name,
                          std::function<void()> job);
    // The object `object` goes, as a cleartext device does when another program locks it.
    void lose(const std::string& object);
    // The kernel detaches `loop`, as when it goes by itself: its BackingFile empties, its file is
    // let go.
    void detach(const std::string& loop);
    // udisks leaves the bus: calls fail as when it is not running.
    void drop_name();
    // udisks comes back, with the same objects.
    void take_name();

    std::vector<Call> calls() const;
    bool has(const std::string& object) const;
    // The DeviceNumber of `object`, whoever owns the name of udisks now; 0 when it has gone.
    dev_t device_number(const std::string& object) const;
    // The descriptor LoopSetup last received (kept open until its loop goes), or -1.
    int received_fd() const;

private:
    struct Unref {
        void operator()(GVariant* value) const { g_variant_unref(value); }
    };
    using Properties = std::map<std::string, std::unique_ptr<GVariant, Unref>>;
    using Object = std::map<std::string, Properties>; // by the interface's last word

    // Runs `job` on the fake's thread and waits for it.
    void on_service(const std::function<void()>& job) const;
    void serve(); // the thread: its main loop
    void start(); // on the thread: connects, exports the root and the manager, takes the name
    void request_name();
    std::string add(const std::string& object, const std::vector<std::string>& interfaces);
    void remove(const std::string& object);
    std::string new_loop(const std::string& backing);
    int number_for(const std::string& kind, int& next) const; // "loop" or "dm_2d", its counter
    GVariant* find(const std::string& object, const std::string& interface,
                   const std::string& name) const;
    void put(const std::string& object, const std::string& interface, const std::string& name,
             GVariant* value);
    std::string device_of(const std::string& object) const;
    std::string cleartext_of(const std::string& loop) const;
    bool gone(const std::string& loop) const; // its BackingFile is empty: detached
    void let_go(const std::string& loop);
    void close_file(const std::string& loop); // it went: the kernel lets go of its file
    void answer(const std::string& object, const std::string& method, GVariant* parameters,
                GDBusMethodInvocation* invocation);
    // What `method` does once it may run (answer() has written it down).
    void respond(const std::string& object, const std::string& method, GVariant* parameters,
                 GDBusMethodInvocation* invocation);
    void later(int ms, std::function<void()> job);  // runs `job` on the fake's thread in `ms`
    bool on_bus(const char* name) const;            // whether the bus name `name` has an owner
    std::string cleartext(const std::string& loop); // makes the cleartext object of `loop`
    void attach(GVariant* parameters, GDBusMethodInvocation* invocation);
    void unlock(const std::string& loop, GVariant* parameters, GDBusMethodInvocation* invocation);
    GVariant* managed_objects() const;

    static void on_call(GDBusConnection*, const char*, const char* object, const char* interface,
                        const char* method, GVariant* parameters, GDBusMethodInvocation* invocation,
                        gpointer self);
    static GVariant* on_get(GDBusConnection*, const char*, const char* object,
                            const char* interface, const char* name, GError** error, gpointer self);

    test_bus::PrivateBus* bus_ = nullptr;
    std::string address_;
    GMainContext* context_ = nullptr;
    GMainLoop* loop_ = nullptr;
    GDBusNodeInfo* node_ = nullptr;
    GDBusInterfaceVTable vtable_{};
    GDBusConnection* connection_ = nullptr;
    std::thread thread_;
    // Touched only on the fake's thread.
    Script script_;
    std::deque<std::vector<std::string>> failures_; // {method, name, message}
    std::map<std::string, std::function<void()>> jobs_;
    std::map<std::string, Object> objects_;
    std::map<std::string, std::vector<guint>> registrations_;
    struct Held {
        std::string method;
        GVariant* parameters;
        GDBusMethodInvocation* invocation;
    };
    std::map<std::string, std::vector<Held>> unlocking_; // the Locks each Unlock holds back
    std::map<std::string, std::string> labels_;
    std::vector<Call> calls_;
    std::map<std::string, int> files_; // each loop's file, open as LoopSetup received it
    int received_fd_ = -1;
    int next_loop_ = 0;
    int next_cleartext_ = 0;
};

} // namespace fake_udisks

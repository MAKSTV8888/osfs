#include <user/api.h>
#include <user/filesystem.h>
#include <user/memory.h>
#include <user/process.h>
#include <user/console.h>

#include <kernel/kernel.h>
#include <kernel/handle.h>
#include <kernel/process.h>
#include <kernel/trace.h>
#include <kernel/memory.h>

#include <shared/app_format.h>

#include <iostream>
#include <cstring>

int main() {
    if (kernel::boot("disk.dat", kernel::BootMode::Normal) != kernel::Status::OK) {
        std::cout << "boot failed\n";
        return 1;
    }

    int passed = 0;
    int failed = 0;

    auto check = [&](const char* name, bool result) {
        if (result) {
            std::cout << "  [PASS] " << name << "\n";
            ++passed;
        }
        else {
            std::cout << "  [FAIL] " << name << "\n";
            ++failed;
        }
        };

    std::cout << "\n=== user::system ===\n";
    check("is_ready", user::system::is_ready());

    user::SystemInfo sys{};
    check("get_system_info", user::system::get_system_info(sys) == user::Status::OK);

    std::cout << "\n=== user::filesystem ===\n";

    check("mkdir /docs",
        user::filesystem::create_dir("/docs") == user::Status::OK);

    check("mkdir /docs duplicate fails",
        user::filesystem::create_dir("/docs") != user::Status::OK);

    check("touch /docs/hello.txt",
        user::filesystem::create_file("/docs/hello.txt") == user::Status::OK);

    const char* text = "Hello from user layer!";
    check("write /docs/hello.txt",
        user::filesystem::write_file("/docs/hello.txt", text,
            static_cast<uint32_t>(std::strlen(text))) == user::Status::OK);

    char buffer[4096]{};
    uint32_t bytes_read = 0;
    check("read /docs/hello.txt",
        user::filesystem::read_file("/docs/hello.txt", buffer,
            sizeof(buffer) - 1, &bytes_read) == user::Status::OK);

    buffer[bytes_read] = '\0';
    check("content matches", std::string(buffer) == text);

    user::DirEntry entries[64]{};
    uint32_t count = 0;
    check("ls /docs returns 1",
        user::filesystem::list_dir("/docs", entries, 64, &count) == user::Status::OK
        && count == 1);

    check("rename /docs/hello.txt -> /docs/world.txt",
        user::filesystem::rename("/docs/hello.txt", "/docs/world.txt") == user::Status::OK);

    check("rm /docs/world.txt",
        user::filesystem::remove("/docs/world.txt") == user::Status::OK);

    check("rm /docs",
        user::filesystem::remove("/docs") == user::Status::OK);

    check("ls / returns 0",
        user::filesystem::list_dir("/", entries, 64, &count) == user::Status::OK
        && count == 0);

    std::cout << "\n=== Handle-based operations ===\n";

    check("touch /handle_test.txt",
        user::filesystem::create_file("/handle_test.txt") == user::Status::OK);

    const kernel::pid_t current_pid = kernel::process_current();

    kernel::handle_t h = kernel::open_file(
        "/handle_test.txt",
        kernel::AccessLevel::User,
        kernel::AccessFlags::ReadWrite
    );
    check("open_file returns valid handle", h != kernel::INVALID_HANDLE);

    const char* htext = "handle data";
    check("write_handle",
        kernel::write_handle(
            h,
            kernel::AccessLevel::User,
            current_pid,
            htext,
            static_cast<uint32_t>(std::strlen(htext))
        ) == kernel::Status::OK);

    char hbuf[4096]{};
    uint32_t hread = 0;
    check("read_handle",
        kernel::read_handle(
            h,
            kernel::AccessLevel::User,
            current_pid,
            hbuf,
            sizeof(hbuf) - 1,
            &hread
        ) == kernel::Status::OK);

    hbuf[hread] = '\0';
    check("handle read content matches", std::string(hbuf) == htext);

    kernel::handle_t kh = kernel::open_file(
        "/handle_test.txt",
        kernel::AccessLevel::Kernel,
        kernel::AccessFlags::ReadWrite
    );
    check("open kernel-level handle", kh != kernel::INVALID_HANDLE);

    check("user cannot read kernel handle",
        kernel::read_handle(
            kh,
            kernel::AccessLevel::User,
            current_pid,
            hbuf,
            sizeof(hbuf),
            &hread
        ) == kernel::Status::AccessDenied);

    check("user cannot close kernel handle",
        kernel::close_handle(
            kh,
            kernel::AccessLevel::User,
            current_pid
        ) == kernel::Status::AccessDenied);

    check("kernel can close kernel handle",
        kernel::close_handle(
            kh,
            kernel::AccessLevel::Kernel,
            kernel::KERNEL_PID
        ) == kernel::Status::OK);

    check("close user handle",
        kernel::close_handle(
            h,
            kernel::AccessLevel::User,
            current_pid
        ) == kernel::Status::OK);

    check("rm /handle_test.txt",
        user::filesystem::remove("/handle_test.txt") == user::Status::OK);

    std::cout << "\n=== Process table ===\n";

    kernel::ProcessInfo kp{};
    check("kernel process exists",
        kernel::process_get_info(kernel::KERNEL_PID, kp));
    check("kernel pid is 0", kp.pid == 0);
    check("kernel level is Kernel", kp.level == kernel::ProcessLevel::Kernel);
    check("kernel name is 'kernel'", std::string(kp.name) == "kernel");

    kernel::pid_t cmd_pid = kernel::process_create("cmd", kernel::ProcessLevel::User);
    check("create cmd process", cmd_pid != kernel::INVALID_PID);

    kernel::ProcessInfo cp{};
    check("cmd process exists", kernel::process_get_info(cmd_pid, cp));
    check("cmd is Created", cp.state == kernel::ProcessState::Created);
    check("cmd is User level", cp.level == kernel::ProcessLevel::User);
    check("cmd stack allocated", cp.stack_base != kernel::memory::INVALID_VADDR);
    check("cmd stack pages = 4", cp.stack_pages == kernel::DEFAULT_STACK_PAGES);
    check("cmd stack top is valid",
        cp.stack_top == cp.stack_base + cp.stack_pages * kernel::memory::PAGE_SIZE);

    kernel::pid_t drv_pid = kernel::process_create("fs_driver", kernel::ProcessLevel::System);
    check("create system process", drv_pid != kernel::INVALID_PID);

    kernel::ProcessInfo dp{};
    check("driver process exists", kernel::process_get_info(drv_pid, dp));
    check("driver is System level", dp.level == kernel::ProcessLevel::System);
    check("driver stack allocated", dp.stack_base != kernel::memory::INVALID_VADDR);
    check("driver stack pages = 4", dp.stack_pages == kernel::DEFAULT_STACK_PAGES);

    check("cannot kill kernel", !kernel::process_kill(kernel::KERNEL_PID));
    check("can kill cmd", kernel::process_kill(cmd_pid));
    check("cmd gone", !kernel::process_exists(cmd_pid));
    check("can kill driver", kernel::process_kill(drv_pid));
    check("driver gone", !kernel::process_exists(drv_pid));
    std::cout << "\n=== Handle-based user API ===\n";

    check("touch /hfile.txt",
        user::filesystem::create_file("/hfile.txt") == user::Status::OK);

    user::filesystem::handle_t uh = user::filesystem::open("/hfile.txt");
    check("open returns valid handle", uh != user::filesystem::INVALID_HANDLE);

    const char* utext = "user handle write";
    check("write through handle",
        user::filesystem::write(uh, utext,
            static_cast<uint32_t>(std::strlen(utext))) == user::Status::OK);

    char ubuf[4096]{};
    uint32_t ubytes = 0;
    check("read through handle",
        user::filesystem::read(uh, ubuf, sizeof(ubuf) - 1, &ubytes) == user::Status::OK);

    ubuf[ubytes] = '\0';
    check("content matches", std::string(ubuf) == utext);

    check("close handle",
        user::filesystem::close(uh) == user::Status::OK);

    check("convenience read_file works", [&]() {
        uint32_t br = 0;
        char buf[4096]{};
        return user::filesystem::read_file("/hfile.txt", buf, sizeof(buf) - 1, &br) == user::Status::OK
            && std::string(buf, br) == utext;
        }());

    check("rm /hfile.txt",
        user::filesystem::remove("/hfile.txt") == user::Status::OK);

    std::cout << "\n=== Handle ownership ===\n";

    check("touch /owned.txt",
        user::filesystem::create_file("/owned.txt") == user::Status::OK);

    kernel::handle_t h1 = kernel::open_file(
        "/owned.txt",
        kernel::AccessLevel::User,
        kernel::AccessFlags::ReadWrite
    );
    check("open handle", h1 != kernel::INVALID_HANDLE);

    kernel::HandleInfo he{};
    check("handle has owner", kernel::handle_get_info(h1, he));
    check("owner is current pid", he.owner_pid == kernel::process_current());

    kernel::pid_t other = kernel::process_create("other", kernel::ProcessLevel::User);
    check("create other process", other != kernel::INVALID_PID);

    kernel::pid_t saved_pid = kernel::process_current();
    kernel::process_set_current(other);

    char tbuf[64]{};
    uint32_t tbytes = 0;
    check("other process cannot read h1",
        kernel::read_handle(
            h1,
            kernel::AccessLevel::User,
            other,
            tbuf,
            sizeof(tbuf),
            &tbytes
        ) == kernel::Status::AccessDenied);

    kernel::process_set_current(saved_pid);

    const char* otext = "owned data";
    check("owner can write",
        kernel::write_handle(
            h1,
            kernel::AccessLevel::User,
            saved_pid,
            otext,
            static_cast<uint32_t>(std::strlen(otext))
        ) == kernel::Status::OK);

    check("kill other", kernel::process_kill(other));

    check("close h1",
        kernel::close_handle(
            h1,
            kernel::AccessLevel::User,
            saved_pid
        ) == kernel::Status::OK);

    check("rm /owned.txt",
        user::filesystem::remove("/owned.txt") == user::Status::OK);

    std::cout << "\n=== Syscall trace ===\n";

    uint32_t trace_count = kernel::trace::get_trace_count();
    check("trace has entries", trace_count > 0);

    char trace_buf[256]{};
    check("can read first trace entry",
        kernel::trace::get_trace_entry(0, trace_buf, sizeof(trace_buf)));

    if (trace_count > 0) {
        std::cout << "  trace count: " << trace_count << "\n";
        std::cout << "  last 5 entries:\n";

        const uint32_t start = (trace_count > 5) ? trace_count - 5 : 0;
        for (uint32_t i = start; i < trace_count; ++i) {
            char buf[256]{};
            if (kernel::trace::get_trace_entry(i, buf, sizeof(buf))) {
                std::cout << "    " << buf << "\n";
            }
        }
    }

    std::cout << "\n=== Memory manager ===\n";

    check("total pages is 1024",
        kernel::memory::get_total_pages() == 1024);

    const uint32_t baseline_free = kernel::memory::get_free_pages();
    check("system stack already consumes pages",
        baseline_free == kernel::memory::get_total_pages() - kernel::DEFAULT_STACK_PAGES);

    kernel::pid_t mem_pid = kernel::process_create("memtest", kernel::ProcessLevel::User);
    check("create memtest process", mem_pid != kernel::INVALID_PID);
    check("memtest starts with stack pages",
        kernel::memory::get_pages_for_pid(mem_pid) == kernel::DEFAULT_STACK_PAGES);

    kernel::memory::vaddr_t v1 = kernel::memory::alloc(mem_pid, 4);
    check("alloc 4 pages", v1 != kernel::memory::INVALID_VADDR);
    check("pid owns 8 pages total",
        kernel::memory::get_pages_for_pid(mem_pid) == kernel::DEFAULT_STACK_PAGES + 4);

    kernel::memory::vaddr_t v2 = kernel::memory::alloc(mem_pid, 2);
    check("alloc 2 more pages", v2 != kernel::memory::INVALID_VADDR);
    check("pid owns 10 pages total",
        kernel::memory::get_pages_for_pid(mem_pid) == kernel::DEFAULT_STACK_PAGES + 4 + 2);

    const char* test_data = "hello from virtual memory";
    const uint32_t test_len = static_cast<uint32_t>(std::strlen(test_data));

    check("write to vaddr",
        kernel::memory::write(mem_pid, v1, test_data, test_len) == kernel::Status::OK);

    char read_buf[256]{};
    check("read from vaddr",
        kernel::memory::read(mem_pid, v1, read_buf, test_len) == kernel::Status::OK);

    read_buf[test_len] = '\0';
    check("read content matches", std::string(read_buf) == test_data);

    kernel::pid_t other_pid = kernel::process_create("other", kernel::ProcessLevel::User);
    check("other cannot read",
        kernel::memory::read(other_pid, v1, read_buf, test_len) == kernel::Status::AccessDenied);
    check("other cannot write",
        kernel::memory::write(other_pid, v1, test_data, test_len) == kernel::Status::AccessDenied);
    kernel::process_kill(other_pid);

    check("free v1", kernel::memory::free(v1));
    check("pid owns 6 pages after free",
        kernel::memory::get_pages_for_pid(mem_pid) == kernel::DEFAULT_STACK_PAGES + 2);

    check("kill frees all", kernel::process_kill(mem_pid));
    check("pid owns 0 pages",
        kernel::memory::get_pages_for_pid(mem_pid) == 0);
    check("pages return to baseline",
        kernel::memory::get_free_pages() == baseline_free);

    std::cout << "\n=== User memory API ===\n";

    user::memory::vaddr_t uv = user::memory::alloc(2);
    check("user alloc 2 pages", uv != user::memory::INVALID_VADDR);

    const char* umsg = "hello from user memory";
    const uint32_t umsg_len = static_cast<uint32_t>(std::strlen(umsg));

    check("user write memory",
        user::memory::write(uv, umsg, umsg_len) == user::Status::OK);

    char ubuf2[256]{};
    check("user read memory",
        user::memory::read(uv, ubuf2, umsg_len) == user::Status::OK);

    ubuf2[umsg_len] = '\0';
    check("user memory content matches", std::string(ubuf2) == umsg);

    kernel::pid_t saved_pid2 = kernel::process_current();
    kernel::pid_t foreign_pid = kernel::process_create("foreign", kernel::ProcessLevel::User);
    check("create foreign process", foreign_pid != kernel::INVALID_PID);

    kernel::process_set_current(foreign_pid);
    check("foreign cannot read user memory",
        user::memory::read(uv, ubuf2, umsg_len) == user::Status::AccessDenied);
    kernel::process_set_current(saved_pid2);

    check("user free memory",
        user::memory::free(uv) == user::Status::OK);

    check("kill foreign process", kernel::process_kill(foreign_pid));

    std::cout << "\n=== Console ===\n";

    check("console write", []() {
        user::console::write("console write test... ");
        return true;
        }());

    check("console writeln", []() {
        user::console::writeln("console writeln test");
        return true;
        }());

    check("console clear", []() {
        user::console::clear();
        return true;
        }());

    std::cout << "\n=========================\n";
    std::cout << "  Passed: " << passed << "\n";
    std::cout << "  Failed: " << failed << "\n";
    std::cout << "=========================\n\n";

    kernel::shutdown();
    return (failed == 0) ? 0 : 1;
}
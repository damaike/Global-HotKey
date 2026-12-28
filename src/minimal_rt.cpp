#include <windows.h>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <string>

// Minimal C++ runtime for -fno-exceptions -fno-rtti -nostdlib++ builds.
// Eliminates ~360 KiB of unused libc++abi (cxa_demangle), libunwind, and MinGW gdtoa/pformat!

void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) ExitProcess(1);
    return p;
}

void* operator new[](std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) ExitProcess(1);
    return p;
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return std::malloc(size ? size : 1);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    return std::malloc(size ? size : 1);
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

extern "C" {

void __cxa_pure_virtual() {
    ExitProcess(1);
}

// Thread-safe local static initialization guards using Win32 SRWLOCK
static SRWLOCK g_guardLock = SRWLOCK_INIT;

int __cxa_guard_acquire(uint64_t* guard) {
    if (__atomic_load_n(reinterpret_cast<uint8_t*>(guard), __ATOMIC_ACQUIRE)) return 0;
    AcquireSRWLockExclusive(&g_guardLock);
    if (__atomic_load_n(reinterpret_cast<uint8_t*>(guard), __ATOMIC_RELAXED)) {
        ReleaseSRWLockExclusive(&g_guardLock);
        return 0;
    }
    return 1;
}

void __cxa_guard_release(uint64_t* guard) {
    __atomic_store_n(reinterpret_cast<uint8_t*>(guard), 1, __ATOMIC_RELEASE);
    ReleaseSRWLockExclusive(&g_guardLock);
}

void __cxa_guard_abort(uint64_t*) {
    ReleaseSRWLockExclusive(&g_guardLock);
}

} // extern "C"

namespace std {
inline namespace __1 {

void __libcpp_verbose_abort(const char*, ...) noexcept {
    ExitProcess(1);
}

// Fast 64-bit FNV-1a / Murmur-style hash for libc++ unordered_map / unordered_set
[[__gnu__::__pure__]] size_t __hash_memory(_LIBCPP_NOESCAPE const void* ptr, size_t size) noexcept {
    const auto* p = static_cast<const uint8_t*>(ptr);
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < size; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return static_cast<size_t>(h);
}

// Small prime table + trial division for unordered_map bucket sizing
size_t __next_prime(size_t n) {
    static constexpr size_t kSmallPrimes[] = {
        2, 5, 11, 23, 47, 97, 197, 397, 797, 1597, 3203, 6421, 12853, 25717, 51437
    };
    for (size_t p : kSmallPrimes) {
        if (p >= n) return p;
    }
    if ((n & 1) == 0) ++n;
    while (true) {
        bool prime = true;
        for (size_t d = 3; d * d <= n; d += 2) {
            if (n % d == 0) { prime = false; break; }
        }
        if (prime) return n;
        n += 2;
    }
}

// Explicit -fno-exceptions instantiations of std::string and std::wstring
template class basic_string<char>;
template class basic_string<wchar_t>;

} // namespace __1
} // namespace std

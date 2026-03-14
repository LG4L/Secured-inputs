#pragma once
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#ifdef _WIN32
    #include <conio.h>
    #include <windows.h>
#else
    #include <termios.h>
    #include <unistd.h>
    #include <sys/mman.h>
    #include <string.h> 
#endif

namespace detail
{
    inline void secure_zero(void* ptr, std::size_t n) noexcept
    {
        if (!ptr || n == 0)
        {
            return;
        }
#if defined(_WIN32)
        SecureZeroMemory(ptr, n);
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 25))
        explicit_bzero(ptr, n);
#elif defined(__OpenBSD__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__APPLE__)
        explicit_bzero(ptr, n);
#else
        volatile unsigned char* p = static_cast<volatile unsigned char*>(ptr);
        while (n--) *p++ = 0;
#endif
    }

    struct MemLock
    {
        void* ptr;
        std::size_t size;
        bool locked;

        MemLock(void* p, std::size_t s) : ptr(p), size(s), locked(false)
        {
            if (!ptr || size == 0)
            {
                return;
            }
#ifdef _WIN32
            locked = VirtualLock(ptr, size) != 0;
#else
            locked = (mlock(ptr, size) == 0);
#endif
        }
        ~MemLock()
        {
            if (locked)
            {
#ifdef _WIN32
                VirtualUnlock(ptr, size);
#else
                munlock(ptr, size);
#endif
            }
        }
        MemLock(const MemLock&) = delete;
        MemLock& operator=(const MemLock&) = delete;
    };

#ifndef _WIN32
    struct TermGuard
    {
        struct termios saved;
        bool active;

        TermGuard() : active(false) {}

        bool save()
        {
            if (tcgetattr(STDIN_FILENO, &saved) == 0)
            {
                active = true;
                return true;
            }
            return false;
        }

        bool apply(struct termios& t)
        {
            return tcsetattr(STDIN_FILENO, TCSANOW, &t) == 0;
        }

        ~TermGuard()
        {
            if (active)
            {
                tcsetattr(STDIN_FILENO, TCSANOW, &saved);
            }
        }

        TermGuard(const TermGuard&) = delete;
        TermGuard& operator=(const TermGuard&) = delete;
    };
#endif
}

struct SecureString
{
    std::string value;

    SecureString() = default;
    explicit SecureString(std::string&& s) : value(std::move(s)) {}

    ~SecureString()
    {
        if (!value.empty())
        {
            detail::secure_zero(&value[0], value.size());
            value.clear();
            std::string().swap(value);
        }
    }

    SecureString(const SecureString&) = delete;
    SecureString& operator=(const SecureString&) = delete;

    SecureString(SecureString&&) = default;
    SecureString& operator=(SecureString&&) = default;
};

class SecureInput
{
public:
    static void cleanBuffer(std::vector<char>& b)
    {
        if (!b.empty())
        {
            detail::secure_zero(b.data(), b.size());
            b.clear();
            b.shrink_to_fit();
        }
    }

    static void wipeString(std::string& s)
    {
        if (!s.empty())
        {
            detail::secure_zero(&s[0], s.size());
            s.clear();
            std::string().swap(s);
        }
    }

    static SecureString read(const std::string& prompt, bool mask = true, size_t maxLength = 128)
    {
        std::cout << prompt << std::flush;

        std::vector<char> buffer;
        buffer.reserve(maxLength + 1);
        detail::MemLock lock(buffer.data(), (maxLength + 1) * sizeof(char));

        try
        {
#ifndef _WIN32
            detail::TermGuard term;
            if (term.save())
            {
                struct termios newt = term.saved;
                newt.c_lflag &= ~static_cast<tcflag_t>(ECHO);
                term.apply(newt);
            }
#endif
            int ch;
            while (true)
            {
#ifdef _WIN32
                ch = _getch();
#else
                ch = getchar();
#endif
                if (ch == '\r' || ch == '\n')
                {
                    break;
                }

                if (ch == EOF)
                {
                    break;
                }

                if (ch == '\b' || ch == 127)
                {
                    if (!buffer.empty())
                    {
                        detail::secure_zero(&buffer.back(), 1);
                        buffer.pop_back();
                        std::cout << "\b \b" << std::flush;
                    }
                }
                else if (ch >= 32 && ch < 127 && buffer.size() < maxLength)
                {
                    buffer.push_back(static_cast<char>(ch));
                    if (mask)
                    {
                        std::cout << '*' << std::flush;
                    }
                    else
                    {
                        std::cout << static_cast<char>(ch) << std::flush;
                    }
                }
            }
        }
        catch (...)
        {
            cleanBuffer(buffer);
            throw;
        }

        std::cout << '\n' << std::flush;

        std::string raw(buffer.begin(), buffer.end());
        cleanBuffer(buffer);

        detail::MemLock lockResult(
            raw.empty() ? nullptr : &raw[0],
            raw.size()
        );

        return SecureString(std::move(raw));
    }

    static int readInt(const std::string& prompt, int minVal, int maxVal)
    {
        while (true)
        {
            SecureString secure = read(prompt, false, 10);
            std::string& raw = secure.value;
            try
            {
                std::size_t pos = 0;
                long val = std::stol(raw, &pos);
                if (pos != 0 && val >= minVal && val <= maxVal)
                {
                    return static_cast<int>(val);
                }
            }
            catch (...)
            {
            }
            std::cout << "[-] Valeur invalide, reessayez.\n";
        }
    }
};

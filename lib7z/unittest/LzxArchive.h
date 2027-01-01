// LzxArchive.h
// Copyright @ 2027 MPL. All rights reserved.

#ifndef __LZX_ARCHIVE_H
#define __LZX_ARCHIVE_H

#include <cstdint>
#include <fstream>
#include <string>

// Makes Amiga LZX archives for unit testing: arcHeader() followed by any number of storedFile().
class LzxArchive
{
public:
    // a file that is not compressed, from the 1st of June at noon
    static std::string storedFile(const std::string &name, const std::string &data, unsigned yearCode)
    {
        const uint32_t date = (1u << 27) | (5u << 23) | (yearCode << 17) | (12u << 12);
        std::string start("\x0F\0", 2), end;
        addNumber(start, (uint32_t)data.size());
        addNumber(start, (uint32_t)data.size());
        start += std::string("\x0A\0\0\0\0\x0A\0\0", 8);
        for (int i = 3; i >= 0; i--) start += (char)(date >> (8 * i));
        addNumber(start, crc(data));
        end += (char)name.size();
        end += name;
        const uint32_t headerCrc = crc(start + std::string(4, '\0') + end);
        addNumber(start, headerCrc);
        return start + end + data;
    }

    static std::string arcHeader() { return std::string("LZX\0\x0C\0\x0A\x04\0\0", 10); }

    static void write(const std::wstring &path, const std::string &data)
    {
        std::ofstream(std::string(path.begin(), path.end()).c_str(), std::ios::binary) << data;
    }

private:
    static void addNumber(std::string &s, uint32_t v)
    {
        for (int i = 0; i < 4; i++) s += (char)(v >> (8 * i));
    }

    static uint32_t crc(const std::string &s)
    {
        uint32_t v = 0xFFFFFFFF;
        for (size_t i = 0; i < s.size(); i++)
        {
            v ^= (unsigned char)s[i];
            for (int k = 0; k < 8; k++) v = (v >> 1) ^ (v & 1 ? 0xEDB88320 : 0);
        }
        return ~v;
    }
};

#endif

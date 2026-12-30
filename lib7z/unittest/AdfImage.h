// AdfImage.h
// Copyright @ 2026 MPL. All rights reserved.

#ifndef __ADF_IMAGE_H
#define __ADF_IMAGE_H

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

// Makes images of Amiga floppy disks for unit testing.
class AdfImage
{
public:
    static const unsigned blockSize = 512;
    static const unsigned root = 880;

    AdfImage(bool ffs): ffs(ffs), data(1760 * blockSize), next(2)
    {
        data[0] = 'D';
        data[1] = 'O';
        data[2] = 'S';
        data[3] = ffs ? 1 : 0;
        put(root, 0, 2);
        put(root, 12, 72);
        setName(root, "Test");
        put(root, 508, 1);
        setChecksum(root);
    }

    unsigned addFolder(unsigned parent, unsigned slot, const std::string &name)
    {
        const unsigned block = next++;
        addHeader(parent, slot, block, name, 2);
        return block;
    }

    // returns the first block of data
    unsigned addFile(unsigned parent, unsigned slot, const std::string &name, const std::string &content)
    {
        const unsigned block = next++;
        const unsigned firstData = next;
        const unsigned step = ffs ? blockSize : blockSize - 24;
        put(block, 324, content.size());
        unsigned table = block;
        unsigned count = 0;
        for (size_t pos = 0; pos < content.size(); pos += step, count++)
        {
            if (count == 72)
            {
                const unsigned extension = next++;
                put(extension, 0, 16);
                put(extension, 508, -3);
                put(table, 504, extension);
                setChecksum(table);
                table = extension;
                count = 0;
            }
            const unsigned cur = next++;
            const std::string part = content.substr(pos, step);
            put(table, 308 - count * 4, cur);
            std::copy(part.begin(), part.end(), data.begin() + cur * blockSize + (ffs ? 0 : 24));
            if (!ffs)
            {
                put(cur, 0, 8);
                put(cur, 12, part.size());
                setChecksum(cur);
            }
        }
        setChecksum(table);
        addHeader(parent, slot, block, name, -3);
        return firstData;
    }

    void write(const std::wstring &path)
    {
        std::ofstream out(std::string(path.begin(), path.end()).c_str(), std::ios::binary);
        out.write((const char *)&data[0], data.size());
    }

    bool ffs;
    std::vector<unsigned char> data;

private:
    unsigned next;

    void put(unsigned block, unsigned offset, unsigned value)
    {
        for (int i = 0; i < 4; i++)
            data[block * blockSize + offset + i] = (unsigned char)(value >> (24 - 8 * i));
    }

    void setName(unsigned block, const std::string &name)
    {
        data[block * blockSize + 432] = (unsigned char)name.size();
        std::copy(name.begin(), name.end(), data.begin() + block * blockSize + 433);
    }

    void setChecksum(unsigned block)
    {
        put(block, 20, 0);
        unsigned sum = 0;
        for (unsigned i = 0; i < blockSize; i += 4)
        {
            const unsigned char *p = &data[block * blockSize + i];
            sum += (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
        }
        put(block, 20, 0 - sum);
    }

    void addHeader(unsigned parent, unsigned slot, unsigned block, const std::string &name, int kind)
    {
        put(block, 0, 2);
        put(block, 420, 5000); // 1991-09-10
        put(block, 424, 12 * 60);
        setName(block, name);
        put(block, 508, kind);
        setChecksum(block);
        put(parent, 24 + slot * 4, block);
        setChecksum(parent);
    }
};

#endif

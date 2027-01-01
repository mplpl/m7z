// Copyright @ 2016-2027 MPL. All rights reserved.

#include <sys/time.h>
#include <string>
#include "gtest/gtest.h"
#include "../lib7z.h"
#include "MLCallbackTest.h"
#include "AdfImage.h"
#include "LzxArchive.h"
#include <fstream>
#include <iostream>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>

using namespace lib7z;
using namespace Lib7zReturnCode;

class CommonTest : public ::testing::Test, public ::testing::WithParamInterface<const wchar_t *>
{
protected:
    
    std::wstring testDir = L"/tmp/lib7z_tests/t1";
    std::vector<std::wstring> testFiles = {L"/tmp/lib7z_tests/t1/1.tmp",
                                           L"/tmp/lib7z_tests/t1/2.tmp",
                                           L"/tmp/lib7z_tests/t1/3.tmp"};
    std::vector<std::wstring> testFiles2 ={L"t1/1.tmp", L"t1/2.tmp", L"t1/3.tmp"};
    
    std::wstring archFile;
    std::wstring outDir;

    virtual void SetUp()
    {
        archFile = tempDir() + L"/1." + GetParam();
        outDir = tempDir() + L"/out";
        generateTestFiles();
    }
    
    virtual void TearDown()
    {
        deleteTestFiles();
    }
    
    std::wstring tempDir()
    {
        return L"/tmp/lib7z_tests/" + std::to_wstring(getpid());
    }
                        
    void generateTestFiles()
    {
        if (access("/tmp/lib7z_tests", F_OK))
        {
            ASSERT_EQ(mkdir("/tmp/lib7z_tests", S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH), 0);
        }
        
        auto tempdir = tempDir();
        std::string tempDirCs(tempdir.begin(), tempdir.end());
        if (access(tempDirCs.c_str(), F_OK))
        {
            ASSERT_EQ(mkdir(tempDirCs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH), 0);
        }
        
        std::string testDirCs(testDir.begin(), testDir.end());
        if (access(testDirCs.c_str(), F_OK))
        {
            ASSERT_EQ(mkdir(testDirCs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH), 0);
        }
        
        std::string outDirCs(outDir.begin(), outDir.end());
        if (access(outDirCs.c_str(), F_OK))
        {
            ASSERT_EQ(mkdir(outDirCs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH), 0);
        }
        
        for (auto it = testFiles.begin(); it < testFiles.end(); it++) {
            std::string fname( it->begin(), it->end());
            std::ofstream fout(fname.c_str());
            for (int i = 0; i < 5000; i++)
            {
                fout << "wferfjhefjkvhdfhivwerqepojvqs,c xsfvjsfhvqwr";
            }
            fout.close();
        }
    }

    void deleteTestFiles()
    {
        system("rm -rf /tmp/lib7z_tests");
    }

    void printAll(std::vector<DirectoryItem> &retValue)
    {
        for (auto it = retValue.begin(); it < retValue.end(); it++) {
            std::wcout << it->name.c_str()
                << "    " << it->size
                << "     " << it->sizeCompressed
                << "     " << it->attrs.c_str()
                << "     " << it->creationTime.c_str()
                << "     " << it->modificationTime.c_str()
                << "     " << it->accessTime.c_str()
                << "\n";
        }
    }

    int list(std::wstring arch)
    {
        std::vector<DirectoryItem> retValue;
        int result = MLListArchive(arch, retValue, ucallback);
        EXPECT_EQ(result, 0) << "Error while listing archive (" << result << ":" << result << ")";
        //printAll(retValue);
        return retValue.size();
    }

    std::wstring baseName(std::wstring const &path)
    {
      return path.substr(path.find_last_of(L"/\\") + 1);
    }
    
    std::string content(const std::wstring &path)
    {
        std::ifstream in(std::string(path.begin(), path.end()).c_str(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    
    std::map<std::wstring, std::string> contentAll()
    {
        const std::wstring out = outDir + L"/" + std::to_wstring(++_outCount);
        EXPECT_EQ(MLExtractFromArchive(archFile, out, {}, ucallback), 0);
        std::vector<DirectoryItem> items;
        EXPECT_EQ(MLListArchive(archFile, items, ucallback), 0);
        std::map<std::wstring, std::string> res;
        for (auto it = items.begin(); it < items.end(); it++)
            res[it->name] = content(out + L"/" + it->name);
        return res;
    }
    
    MLCallbackTest ucallback;
    std::vector<DirectoryItem> retValue;
    
private:
    int _outCount = 0;
};

INSTANTIATE_TEST_CASE_P(Formats, CommonTest, ::testing::Values(L"7z", L"zip", L"wim", L"arj", L"lha", L"lzh", L"tar", L"adf", L"lzx"));

class HeaderProtectionTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, HeaderProtectionTest, ::testing::Values(L"7z"));

class EncryptionTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, EncryptionTest, ::testing::Values(L"7z", L"zip"));

class UpdateTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, UpdateTest, ::testing::Values(L"7z", L"zip", L"wim", L"arj", L"lha", L"lzh", L"tar", L"lzx"));

TEST_P(CommonTest, PackingAndList)
{
	std::vector<std::wstring> files;
    files.push_back(testDir);
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    // lzx stores a folder only if it is empty
    const int count = std::wstring(GetParam()) == L"lzx" ? 3 : 4;
    ASSERT_EQ(list(archFile), count) << "Incorrect number of items listes";
}

TEST_P(CommonTest, PackingSelectedAndList)
{
	std::vector<std::wstring> files;
    files.push_back(testFiles[0]);
    files.push_back(testFiles[2]);
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    ASSERT_EQ(list(archFile), 2) << "Incorrect number of items listes";
}

TEST_P(CommonTest, ExtractSelected)
{
	std::vector<std::wstring> files;
	files.push_back(testDir);
	int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
	files.clear();
	files.push_back(testFiles2[1]);
    files.push_back(testFiles2[2]);
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    // check content
    for (int i = 1; i <= 2; i++)
    {
        std::string a = content(testDir + L"/" + baseName(testFiles2[i]));
        std::string b = content(outDir + L"/" + baseName(testFiles2[i]));
        ASSERT_EQ(a, b) << "Error in extracted file " << baseName(testFiles2[i])
                        << " content (" << a << ":" << b << ")";
    }
}

TEST_P(EncryptionTest, PackAndExtractEncrypted)
{
    std::vector<std::wstring> files;
    files.push_back(testDir);
    ucallback.setPassword(L"test");
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    files.clear();
    ucallback.setPassword(L"test");
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    EXPECT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    // check content
    for (auto it = testFiles2.begin(); it != testFiles2.end(); ++it)
    {
        std::string a = content(testDir + L"/" + baseName(testFiles2[0]));
        std::string b = content(outDir + L"/" + testFiles2[0]);
        ASSERT_EQ(a, b) << "Error in extracted file " << baseName(testFiles2[0])
                        << " content (" << a << ":" << b << ")";
    }
    
    files.clear();
    ucallback.setPassword(L"");
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    EXPECT_TRUE(result == ExtractOperationResult::kWrongPassword ||
                result == ExtractOperationResult::kDataErrorPassword) << "Incorrect return while extracting encrypted archive with wrong password("
    	 << result << ":" << result << ")\n";
}

TEST_P(HeaderProtectionTest, PackAndListWithHeaderEncrypted)
{
    std::vector<std::wstring> files;
    files.push_back(testDir);
    ucallback.setPassword(L"test");
    int result = MLAddToArchive(archFile, files, ucallback, true);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    ASSERT_EQ(list(archFile), 4) << "Incorrect number of items listes";
    
    // try wrong password
    ucallback.setPassword(L"testXXX");
    std::vector<DirectoryItem> retValue;
    int lresult = MLListArchive(archFile, retValue, ucallback);
    ASSERT_EQ(lresult, 1) << "Encrypted archive listed even with wrong password";
}

TEST_P(CommonTest, PackAndListRandom)
{
    std::map<std::wstring, std::string> files;
    std::string random, far;
    uint32_t v = 1;
    for (int i = 0; i < 300000; i++) random += (char)((v = v * 1103515245 + 12345) >> 16);
    for (int i = 0; i < 6; i++) far += random.substr(0, 65000 + i * 200); // repeats around the window size
    files[L"t1/random"] = random;
    files[L"t1/random2"] = random.substr(0, 1000);
    files[L"t1/far"] = far;
    files[L"t1/zeros"] = std::string(1000000, '\0');
    files[L"t1/empty"] = "";
    files[L"t1/byte"] = "x";
    for (auto it = files.begin(); it != files.end(); ++it)
        std::ofstream("/tmp/lib7z_tests/" + std::string(it->first.begin(), it->first.end()), std::ios::binary) << it->second;
    for (auto it = testFiles2.begin(); it < testFiles2.end(); it++)
        files[*it] = content(L"/tmp/lib7z_tests/" + *it);

    for (int level = 0; level <= 9; level += 9)
    {
        archFile = tempDir() + L"/level" + std::to_wstring(level) + L".lzx";
        ASSERT_EQ(MLAddToArchive(archFile, {testDir}, ucallback, false, level), 0);
        ASSERT_TRUE(contentAll() == files) << level;
    }
}

TEST_P(CommonTest, DoubleExtract)
{
    std::vector<std::wstring> files;
    files.push_back(testFiles[1]);
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    files.clear();
    ucallback.askOverwriteCounter = 0;
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(ucallback.askOverwriteCounter, 1) << "AskOverwrite called incorrect number of times";

}

TEST_P(UpdateTest, RenameTest)
{
    std::vector<std::wstring> files;
    files.push_back(testFiles[0]);
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    files.push_back(L"1.tmp");
    files.push_back(L"1.tmp.new");
    result = MLRenameItemsInArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while renaming item in archive (" << result << ":" << result << ")";
    
    std::vector<DirectoryItem> retValue;
    result = MLListArchive(archFile, retValue, ucallback);
    EXPECT_EQ(result, 0) << "Error while listing archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(retValue.size(), 1) << "Wrong number of items in archive";
    ASSERT_EQ(retValue[0].name, L"1.tmp.new") << "Item has not been renamed";
}

TEST_P(CommonTest, AddWithExclusionsWildcards)
{
    std::vector<std::wstring> files;
    files.push_back(testFiles[0]);
    files.push_back(testFiles[1]);
    std::vector<std::wstring> exclusionWildcards;
    exclusionWildcards.push_back(L"2.*");
    int result = MLAddToArchive(archFile, files, ucallback, false, 1, L"", L"", false, false, exclusionWildcards);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<DirectoryItem> retValue;
    result = MLListArchive(archFile, retValue, ucallback);
    EXPECT_EQ(result, 0) << "Error while listing archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(retValue.size(), 1) << "Wrong number of items in archive";
    ASSERT_EQ(retValue[0].name, L"1.tmp") << "Item has not been excluded";
}

TEST_P(CommonTest, ExtractWithExclusionsWildcards)
{
    int result = MLAddToArchive(archFile, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<std::wstring> exclusionWildcards;
    exclusionWildcards.push_back(L"2.*");
    
    std::vector<std::wstring> files;
    result = MLExtractFromArchive(archFile, outDir, files, ucallback, L"", L"", exclusionWildcards);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    std::string outDirCs(outDir.begin(), outDir.end());
    DIR *dir = opendir(outDirCs.c_str());
    ASSERT_EQ(dir != NULL, true);
    
    struct dirent *entry;
    int count = 0;
    bool found = false;
    while ((entry = readdir(dir)) != NULL) {
        std::string s(entry->d_name);
        if (s == std::string("..") || s == std::string(".")) continue;
        if (s == std::string("2.tmp")) found = true;
        count++;
    }
    closedir(dir);
    
    ASSERT_EQ(found, false) << "2.tmp found";
    ASSERT_EQ(count, 2) << "Item not filtered";
}

TEST_P(UpdateTest, Delete)
{
    int result = MLAddToArchive(archFile, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    std::vector<std::wstring> files;
    files.push_back(L"1.tmp");
    result = MLDeleteFromArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while deleting from archive (" << result << ":" << result << ")";
}

TEST_P(UpdateTest, DeleteFolder)
{
    int result = MLAddToArchive(archFile, {testDir}, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    result = MLDeleteFromArchive(archFile, {L"t1"}, ucallback);
    ASSERT_EQ(result, 0) << "Error while deleting from archive (" << result << ":" << result << ")";
}


TEST_P(UpdateTest, DeleteEmptyFolder)
{
    int result = MLAddToArchive(archFile, {outDir}, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    result = MLDeleteFromArchive(archFile, {L"out"}, ucallback);
    ASSERT_EQ(result, 0) << "Error while deleting from archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, PackingMissingFile)
{
    std::vector<std::wstring> files;
    files.push_back(L"/tmp/missing_file");
    LIB7ZRC result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, ABORT) << "No-error while compressing archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, ExtractMissingFile)
{
    int result = MLAddToArchive(archFile, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<std::wstring> files;
    files.push_back(L"missing_file_444");
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    ASSERT_EQ(result, CANTFINDINARCHIVE) << "No-error while extracting archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, DeleteMissingFile)
{
    int result = MLAddToArchive(archFile, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    std::vector<std::wstring> files;
    files.push_back(L"missing_file_444");
    result = MLDeleteFromArchive(archFile, files, ucallback);
    ASSERT_EQ(result, CANTFINDINARCHIVE) << "No-error while deleting from archive (" << result << ":" << result << ")";
}

// create, list, update, rename, delete and extract
class SingletonsTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, SingletonsTest, ::testing::Values(L"bz", L"bz2", L"gz", L"xz"));

TEST_P(SingletonsTest, PackUnpack)
{
    // I found an issue with older version of m7z about EXC_BAD_ACCESS during extract
    std::vector<std::wstring> files;
    files.push_back(testFiles[1]);
    int result = MLAddToArchive(archFile, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    result = MLExtractFromArchive(archFile, outDir, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
}

class FileNamesEncodingTest : public CommonTest
{
protected:
    const char *localized = "/tmp/lib7z_tests/żółć.txt";

    // "e" + combining acute accent, as macOS often gives it
    const char *accented = "/tmp/lib7z_tests/cafe\xCC\x81.txt";
};

INSTANTIATE_TEST_CASE_P(Formats, FileNamesEncodingTest, ::testing::Values(L"zip", L"lha", L"lzh", L"arj", L"adf", L"lzx"));

TEST_P(FileNamesEncodingTest, Encoding1)
{
    std::ofstream(localized) << "x";
    std::vector<std::wstring> files = {L"/tmp/lib7z_tests/żółć.txt"};
    
    ASSERT_EQ(MLAddToArchive(archFile, files, ucallback, false, 5, L"", L"CP852"), 0);
    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(archFile, items, ucallback, L"CP852"), 0);
    ASSERT_EQ(items.size(), 1u);
    ASSERT_TRUE(items[0].name == L"żółć.txt");
}

TEST_P(FileNamesEncodingTest, Encoding2)
{
    std::ofstream(accented) << "x";
    std::vector<std::wstring> files = {L"/tmp/lib7z_tests/caf\u00E9.txt"};

    ASSERT_EQ(MLAddToArchive(archFile, files, ucallback, false, 5, L"", L"CP850"), 0);
    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(archFile, items, ucallback, L"CP850"), 0);
    ASSERT_EQ(items.size(), 1u);
    ASSERT_TRUE(items[0].name == L"caf\u00E9.txt");
}

class LhaArjSpecialTest : public FileNamesEncodingTest {};
INSTANTIATE_TEST_CASE_P(Formats, LhaArjSpecialTest, ::testing::Values(L"lha", L"lzh", L"arj"));

TEST_P(LhaArjSpecialTest, EncodingRename)
{
    std::ofstream(accented) << "x";
    std::vector<std::wstring> files = {L"/tmp/lib7z_tests/caf\u00E9.txt"};

    ASSERT_EQ(MLAddToArchive(archFile, files, ucallback, false, 5, L"", L"CP850"), 0);
    
    // the archive holds the CP850 code of the letter
    std::string data = content(archFile);
    
    // a name that the encoding does not have is refused, and the archive stays as it was
    files = {L"caf\u00E9.txt", L"\u65E5\u672C.txt"};
    ASSERT_NE(MLRenameItemsInArchive(archFile, files, ucallback, L"", L"CP850"), 0);
    std::string data2 = content(archFile);
    ASSERT_TRUE(data == data2);
}

TEST_P(LhaArjSpecialTest, ShiftJisFolders)
{
    // in Shift_JIS the second letter ends with the byte 0x5C, like a separator
    const std::wstring name = L"t1/\u65E5\u8868.txt";
    std::vector<std::wstring> files = {testDir};
    ASSERT_EQ(MLAddToArchive(archFile, files, ucallback, false, 5, L"", L"SHIFT_JIS"), 0);
    files = {L"t1/1.tmp", name};
    ASSERT_EQ(MLRenameItemsInArchive(archFile, files, ucallback, L"", L"SHIFT_JIS"), 0);

    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(archFile, items, ucallback, L"SHIFT_JIS"), 0);
    int found = 0;
    for (auto it = items.begin(); it < items.end(); it++)
        if (it->name == name || it->name == L"t1/2.tmp") found++;
    ASSERT_EQ(found, 2);

    // a yen sign has the same code as the separator
    files = {L"t1/2.tmp", L"t1/\u00A5.tmp"};
    ASSERT_NE(MLRenameItemsInArchive(archFile, files, ucallback, L"", L"SHIFT_JIS"), 0);
}


class AdfSpecialTest : public CommonTest
{
protected:
    const char *testBig = "/tmp/lib7z_tests/t1/big";
};

INSTANTIATE_TEST_CASE_P(Formats, AdfSpecialTest, ::testing::Values(L"adf"));

TEST_P(AdfSpecialTest, NamesStayInOutputFolder)
{
    AdfImage image(true);
    const unsigned folder = image.addFolder(AdfImage::root, 0, "..");
    image.addFile(folder, 0, "../../x", "x");
    image.write(archFile);

    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(archFile, items, ucallback), 0);
    ASSERT_EQ(items.size(), 2u);
    ASSERT_TRUE(items[0].name == L"_..");
    ASSERT_TRUE(items[1].name == L"_../.._.._x");
}

TEST_P(AdfSpecialTest, NotAmigaDosDisk)
{
    AdfImage image(true);
    image.data[AdfImage::root * AdfImage::blockSize + 100] ^= 1; // wrong checksum
    image.write(archFile);

    std::vector<DirectoryItem> items;
    ASSERT_NE(MLListArchive(archFile, items, ucallback), 0);
}

TEST_P(AdfSpecialTest, ExistingDiskIsNotChanged)
{
    AdfImage image(true);
    image.addFile(AdfImage::root, 0, "a", "x");
    image.write(archFile);
    const std::string before = content(archFile);

    ASSERT_NE(MLAddToArchive(archFile, testFiles, ucallback), 0);
    std::vector<std::wstring> files = {L"a"};
    ASSERT_NE(MLDeleteFromArchive(archFile, files, ucallback), 0);
    ASSERT_TRUE(content(archFile) == before);
}

TEST_P(AdfSpecialTest, TooBigFiles)
{
    std::ofstream(testBig) << std::string(860000, 'x');
    std::vector<std::wstring> files = {testDir};
    ASSERT_EQ(MLAddToArchive(archFile, files, ucallback), DISKFULL);
    ASSERT_NE(access(std::string(archFile.begin(), archFile.end()).c_str(), F_OK), 0);
}

TEST_P(AdfSpecialTest, NamesThatDontFit)
{
    // 31 characters, a letter that is not in ISO-8859-1, and the same name in another case
    const std::wstring names[] = {L"1234567890123456789012345678901", L"\u017C", L"2.TMP"};
    const int errors[] = {(int)NAME_TO_LONG, (int)WRONG_FILE_NAME, (int)FILE_EXISTS};
    for (int i = 0; i < 3; i++)
    {
        const std::wstring dir = tempDir() + L"/names";
        const std::string dirCs(dir.begin(), dir.end());
        mkdir(dirCs.c_str(), S_IRWXU);
        std::vector<std::wstring> files = {L"/tmp/lib7z_tests/t1/2.tmp"};
        const char *path = i == 1 ? "/\xC5\xBC" : i == 0 ? "/1234567890123456789012345678901" : "/2.TMP";
        std::ofstream((dirCs + path).c_str()) << "x";
        files.push_back(dir + L"/" + names[i]);
        ASSERT_EQ(MLAddToArchive(archFile, files, ucallback), errors[i]) << i;
        ASSERT_NE(access(std::string(archFile.begin(), archFile.end()).c_str(), F_OK), 0) << i;
    }
}

TEST_P(AdfSpecialTest, CreateWithParameters)
{
    std::string big; // too big for a DD disk
    for (int i = 0; i < 1000000; i++) big += (char)(i * 7 + i / 251);

    const std::vector<std::wstring> all = {testDir};
    for (int kind = 0; kind < 4; kind++)
    {
        const bool ffs = (kind & 1) != 0, hd = (kind & 2) != 0;
        if (hd) std::ofstream(testBig) << big;
        const std::wstring name = tempDir() + L"/kind" + std::to_wstring(kind) + L".adf";
        const std::vector<std::wstring> params = {ffs ? L"fs=ffs" : L"fs=ofs", hd ? L"format=hd" : L"format=dd"};
        ASSERT_EQ(MLAddToArchive(name, all, ucallback, false, 5, L"", L"", false, false, {}, params), 0) << kind;

        const std::string data = content(name);
        ASSERT_EQ(data.size(), hd ? 1802240u : 901120u);
        ASSERT_EQ(data[3], ffs ? 1 : 0);
        const std::wstring out = outDir + L"/" + std::to_wstring(kind);
        ASSERT_EQ(MLExtractFromArchive(name, out, {}, ucallback), 0);
        for (auto it = testFiles2.begin(); it < testFiles2.end(); it++)
        {
            ASSERT_TRUE(content(out + L"/" + *it) == content(L"/tmp/lib7z_tests/" + *it));
        }
        if (hd) ASSERT_TRUE(content(out + L"/t1/big") == big);
    }
}

TEST_P(AdfSpecialTest, CreateWithWrongParameters)
{
    const std::vector<std::wstring> all = {testDir};
    const std::wstring wrong[] = {L"fs=fat", L"fs", L"format=ed", L"filesystem=ffs", L""};
    for (int i = 0; i < 5; i++)
    {
        const std::vector<std::wstring> params = {wrong[i]};
        ASSERT_EQ(MLAddToArchive(archFile, all, ucallback, false, 5, L"", L"", false, false, {}, params),
                  (int)INVALIDARG) << i;
        ASSERT_NE(access(std::string(archFile.begin(), archFile.end()).c_str(), F_OK), 0) << i;
    }
}

TEST_P(AdfSpecialTest, CreateWithDiskName)
{
    const struct { const wchar_t *param; const wchar_t *encoding; const char *name; } good[] = {
        {L"fs=ofs", L"", "Untitled"},
        {L"name=My Disk", L"", "My Disk"},
        {L"NAME=a=b", L"", "a=b"},
        {L"name=007", L"", "007"}, // not a number
        {L"name=123456789012345678901234567890", L"", "123456789012345678901234567890"},
        {L"name=Cafe\u0301", L"", "Caf\xE9"},
        {L"name=\u017C", L"ISO-8859-2", "\xBF"},
    };
    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++)
    {
        const std::wstring name = tempDir() + L"/name" + std::to_wstring(i) + L".adf";
        ASSERT_EQ(MLAddToArchive(name, testFiles, ucallback, false, 5, L"", good[i].encoding, false, false, {}, {good[i].param}), 0) << i;
        const size_t pos = AdfImage::root * AdfImage::blockSize + 432;
        const std::string data = content(name);
        ASSERT_EQ(data.substr(pos + 1, data[pos]), good[i].name) << i;
    }

    const struct { const wchar_t *param; int error; } wrong[] = {
        {L"name", (int)INVALIDARG},
        {L"name=", (int)INVALIDARG},
        {L"name=1234567890123456789012345678901", (int)NAME_TO_LONG},
        {L"name=a:b", (int)WRONG_FILE_NAME},
        {L"name=a/b", (int)WRONG_FILE_NAME},
        {L"name=\u017C", (int)WRONG_FILE_NAME}, // not in ISO-8859-1
    };
    for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++)
    {
        ASSERT_EQ(MLAddToArchive(archFile, testFiles, ucallback, false, 5, L"", L"", false, false, {}, {wrong[i].param}), wrong[i].error) << i;
        ASSERT_NE(access(std::string(archFile.begin(), archFile.end()).c_str(), F_OK), 0) << i;
    }
}


class LzxSpecialTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, LzxSpecialTest, ::testing::Values(L"lzx"));

TEST_P(LzxSpecialTest, UpdateMergedFiles)
{
    // Merged files are a feature of the LZX format: several small files are compressed
    // together as one solid block.
    
    std::map<std::wstring, std::string> files;
    std::vector<std::wstring> paths;
    for (int i = 0; i < 5; i++)
    {
        const std::wstring name = L"m" + std::to_wstring(i);
        files[name] = std::string(1000 * i, 'a') + "file " + std::to_string(i);
        paths.push_back(testDir + L"/" + name);
        std::ofstream(std::string(paths[i].begin(), paths[i].end())) << files[name];
    }
    ASSERT_EQ(MLAddToArchive(archFile, paths, ucallback), 0);
    ASSERT_TRUE(contentAll() == files);

    ASSERT_EQ(MLRenameItemsInArchive(archFile, {L"m4", L"dir/new"}, ucallback), 0);
    files[L"dir/new"] = files[L"m4"];
    files.erase(L"m4");
    ASSERT_TRUE(contentAll() == files);

    ASSERT_EQ(MLDeleteFromArchive(archFile, {L"m0", L"m2"}, ucallback), 0);
    files.erase(L"m0");
    files.erase(L"m2");
    ASSERT_TRUE(contentAll() == files);

    ASSERT_EQ(MLAddToArchive(archFile, {testFiles[0]}, ucallback), 0);
    files[L"1.tmp"] = content(testFiles[0]);
    ASSERT_TRUE(contentAll() == files);
}

TEST_P(LzxSpecialTest, FoldersWithoutItems)
{
    // LZX does not create items for folders with content, but it does it for empty folders.
    
    // a/x, a/b/y and ab/z, but no items for the folders
    LzxArchive::write(archFile, LzxArchive::arcHeader()
        + LzxArchive::storedFile("a/x", "1", 30)
        + LzxArchive::storedFile("a/b/y", "2", 30)
        + LzxArchive::storedFile("ab/z", "3", 30));

    ASSERT_EQ(MLExtractFromArchive(archFile, outDir + L"/f", {L"a/b"}, ucallback), 0);
    ASSERT_EQ(content(outDir + L"/f/b/y"), "2");
    ASSERT_EQ(MLExtractFromArchive(archFile, outDir + L"/f", {L"b"}, ucallback), CANTFINDINARCHIVE);
    ASSERT_EQ(MLDeleteFromArchive(archFile, {L"b"}, ucallback), CANTFINDINARCHIVE);

    std::map<std::wstring, std::string> files = {{L"c/x", "1"}, {L"c/b/y", "2"}, {L"ab/z", "3"}};
    ASSERT_EQ(MLRenameItemsInArchive(archFile, {L"a", L"c"}, ucallback), 0);
    ASSERT_TRUE(contentAll() == files);

    ASSERT_EQ(MLDeleteFromArchive(archFile, {L"c"}, ucallback), 0);
    files = {{L"ab/z", "3"}};
    ASSERT_TRUE(contentAll() == files);
}

TEST_P(LzxSpecialTest, Years)
{
    // LZX has problem with handling years after 2000 - special fix was made for that.
    
    const struct { unsigned code; const char *year; } years[] = {
        {8, "1978"}, {29, "1999"}, {58, "2000"}, {63, "2005"},
        {30, "2006"}, {50, "2026"}, {57, "2033"}, {0, "2034"}, {7, "2041"},
    };
    const size_t num = sizeof(years) / sizeof(years[0]);
    std::string data = LzxArchive::arcHeader();
    for (size_t i = 0; i < num; i++) data += LzxArchive::storedFile("f" + std::to_string(i), "x", years[i].code);
    LzxArchive::write(archFile, data);
    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(archFile, items, ucallback), 0);
    ASSERT_EQ(items.size(), num);
    for (size_t i = 0; i < num; i++)
        ASSERT_EQ(items[i].modificationTime.substr(0, 4), years[i].year) << years[i].code;

    // the same codes are written
    const std::string file(testFiles[0].begin(), testFiles[0].end());
    for (size_t i = 0; i < num; i++)
    {
        struct tm t = {};
        t.tm_year = std::stoi(years[i].year) - 1900;
        t.tm_mon = 5;
        t.tm_mday = 15;
        t.tm_isdst = -1;
        const struct timeval times[2] = {{mktime(&t), 0}, {mktime(&t), 0}};
        ASSERT_EQ(utimes(file.c_str(), times), 0);
        remove(std::string(archFile.begin(), archFile.end()).c_str());
        ASSERT_EQ(MLAddToArchive(archFile, {testFiles[0]}, ucallback), 0);
        const std::string archive = content(archFile);
        const unsigned dateOffset = 10 + 18;
        const unsigned code = ((unsigned char)archive[dateOffset + 1] & 0x7F) >> 1;
        ASSERT_EQ(code, years[i].code) << years[i].year;
    }
}

TEST_P(LzxSpecialTest, DamagedArchives)
{
    const std::string file = LzxArchive::storedFile("a", "content", 30);
    std::string data = LzxArchive::arcHeader() + file;
    data[data.size() - 1] ^= 1; // the contents
    LzxArchive::write(archFile, data);
    ASSERT_NE(MLExtractFromArchive(archFile, outDir, {}, ucallback), 0);

    data = LzxArchive::arcHeader() + file;
    data[LzxArchive::arcHeader().size() + 2] ^= 1; // the header
    LzxArchive::write(archFile, data);
    std::vector<DirectoryItem> items;
    ASSERT_NE(MLListArchive(archFile, items, ucallback), 0);

    // a damaged archive is not rewritten
    data = LzxArchive::arcHeader() + file + file.substr(0, 20);
    LzxArchive::write(archFile, data);
    ASSERT_NE(MLAddToArchive(archFile, testFiles, ucallback), 0);
    ASSERT_TRUE(content(archFile) == data);
}

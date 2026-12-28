// Copyright @ 2016-2026 MPL. All rights reserved.

#include <string>
#include "gtest/gtest.h"
#include "../lib7z.h"
#include "MLCallbackTest.h"
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <dirent.h>

using namespace lib7z;
using namespace Lib7zReturnCode;

class CommonTest : public ::testing::Test, public ::testing::WithParamInterface<const wchar_t *>
{
    protected:
    
        std::wstring arch1;
    	std::wstring arch2;
    	std::wstring arch3;
    
        std::vector<std::wstring> testFiles = {L"/tmp/t1/1.tmp", L"/tmp/t1/2.tmp", L"/tmp/t1/3.tmp"};
        std::vector<std::wstring> testFiles2 ={L"t1/1.tmp", L"t1/2.tmp", L"t1/3.tmp"};
    
        std::wstring archDir1 = L"/tmp/t1";
    	std::wstring archDir2 = L"/tmp/t2";
    	std::wstring archDir3 = L"/tmp/t3";

        virtual void SetUp()
        {
            arch1 = std::wstring(L"/tmp/1.") + GetParam();
            arch2 = std::wstring(L"/tmp/2.") + GetParam();
            arch3 = std::wstring(L"/tmp/3.") + GetParam();
            generateTestFiles();
        }
        
        virtual void TearDown() 
        {
            deleteTestFiles();
        }
                            
    	void generateTestFiles()
		{
			std::string archDir1cs(archDir1.begin(), archDir1.end());
			mkdir(archDir1cs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
			
			std::string archDir2cs(archDir2.begin(), archDir2.end());
			mkdir(archDir1cs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
			
			std::string archDir3cs(archDir3.begin(), archDir3.end());
			mkdir(archDir1cs.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
			
		    for (auto it = testFiles.begin(); it < testFiles.end(); it++) {
		        std::string fname( it->begin(), it->end());
		        std::ofstream fout(fname.c_str());
		        for (int i = 0; i < 10000; i++)
		        {
		            fout << "wferfjhefjkvhdfhivwerqepojvqs,c xsfvjsfhvqwr";
		        }
		        fout.close();
		    }
		}

		void deleteTestFiles() 
		{
			for (auto it = testFiles.begin(); it < testFiles.end(); it++) {
		        std::string fname(it->begin(), it->end());
		        remove(fname.c_str());
		    }
		    std::string arch1cs(arch1.begin(), arch1.end());
		    remove(arch1cs.c_str());

		    std::string arch2cs(arch2.begin(), arch2.end());
		    remove(arch2cs.c_str());

		    std::string arch3cs(arch3.begin(), arch3.end());
		    remove(arch3cs.c_str());
            
		    std::string archDir1cs(archDir1.begin(), archDir1.end());
            std::ostringstream os1;
            os1 << "rm -rf " << archDir1cs;
            system(os1.str().c_str());
			
            std::string archDir2cs(archDir2.begin(), archDir2.end());
            std::ostringstream os2;
            os2 << "rm -rf " << archDir2cs;
            system(os2.str().c_str());
			
			std::string archDir3cs(archDir3.begin(), archDir3.end());
            std::ostringstream os3;
            os3 << "rm -rf " << archDir3cs;
            system(os3.str().c_str());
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
    
        void readFile(std::wstring path, std::wstring &data)
        {
            std::string pathcs(path.begin(), path.end());
            std::wifstream in(pathcs.c_str(), std::ios::binary);
            data.assign(std::istreambuf_iterator<wchar_t>(in), std::istreambuf_iterator<wchar_t>());
        }
    
		MLCallbackTest ucallback;
	    std::vector<DirectoryItem> retValue;
};

INSTANTIATE_TEST_CASE_P(Formats, CommonTest, ::testing::Values(L"7z", L"zip", L"wim", L"arj", L"lha", L"tar"));

class HeaderProtectionTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, HeaderProtectionTest, ::testing::Values(L"7z"));

class EncryptionTest : public CommonTest {};
INSTANTIATE_TEST_CASE_P(Formats, EncryptionTest, ::testing::Values(L"7z", L"zip"));

TEST_P(CommonTest, PackingAndList)
{
	std::vector<std::wstring> files;
    files.push_back(archDir1);
    int result = MLAddToArchive(arch1, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    ASSERT_EQ(list(arch1), 4) << "Incorrect number of items listes";
}

TEST_P(CommonTest, PackingSelectedAndList)
{
	std::vector<std::wstring> files;
    files.push_back(testFiles[0]);
    files.push_back(testFiles[2]);
    int result = MLAddToArchive(arch3, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(list(arch3), 2) << "Incorrect number of items listes";
}

TEST_P(CommonTest, ExtractSelected)
{
	std::vector<std::wstring> files;
	files.push_back(archDir1);
	int result = MLAddToArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
	files.clear();
	files.push_back(testFiles2[1]);
    files.push_back(testFiles2[2]);
    result = MLExtractFromArchive(arch2, archDir2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    // check content
    for (int i = 1; i <= 2; i++)
    {
        std::wstring a, b;
        readFile(archDir1 + L"/" + baseName(testFiles2[i]), a);
        readFile(archDir2 + L"/" + baseName(testFiles2[i]), b);
        ASSERT_EQ(a, b) << "Error in extracted file " << baseName(testFiles2[i])
                        << " content (" << a << ":" << b << ")";
    }
}

TEST_P(EncryptionTest, PackAndExtractEncrypted)
{
    std::vector<std::wstring> files;
    files.push_back(archDir1);
    ucallback.setPassword(L"test");
    int result = MLAddToArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    files.clear();
    ucallback.setPassword(L"test");
    result = MLExtractFromArchive(arch2, archDir3, files, ucallback);
    EXPECT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    // check content
    std::wstring a, b;
    for (auto it = testFiles2.begin(); it != testFiles2.end(); ++it)
    {
        readFile(archDir1 + L"/" + baseName(testFiles2[0]), a);
        readFile(archDir3 + L"/" + testFiles2[0], b);
        ASSERT_EQ(a, b) << "Error in extracted file " << baseName(testFiles2[0])
                        << " content (" << a << ":" << b << ")";
    }
    
    files.clear();
    ucallback.setPassword(L"");
    result = MLExtractFromArchive(arch2, archDir3, files, ucallback);
    EXPECT_TRUE(result == ExtractOperationResult::kWrongPassword ||
                result == ExtractOperationResult::kDataErrorPassword) << "Incorrect return while extracting encrypted archive with wrong password("
    	 << result << ":" << result << ")\n";
}

TEST_P(HeaderProtectionTest, PackAndListWithHeaderEncrypted)
{
    std::vector<std::wstring> files;
    files.push_back(archDir1);
    ucallback.setPassword(L"test");
    int result = MLAddToArchive(arch2, files, ucallback, true);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    ASSERT_EQ(list(arch2), 4) << "Incorrect number of items listes";
    
    // try wrong password
    ucallback.setPassword(L"testXXX");
    std::vector<DirectoryItem> retValue;
    int lresult = MLListArchive(arch2, retValue, ucallback);
    ASSERT_EQ(lresult, 1) << "Encrypted archive listed even with wrong password";
}

TEST_P(CommonTest, DoubleExtract)
{
    std::vector<std::wstring> files;
    files.push_back(testFiles[1]);
    int result = MLAddToArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    result = MLExtractFromArchive(arch2, archDir3, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    files.clear();
    ucallback.askOverwriteCounter = 0;
    result = MLExtractFromArchive(arch2, archDir3, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(ucallback.askOverwriteCounter, 1) << "AskOverwrite called incorrect number of times";

}

TEST_P(CommonTest, RenameTest)
{
    std::vector<std::wstring> files;
    files.push_back(testFiles[0]);
    int result = MLAddToArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    files.push_back(L"1.tmp");
    files.push_back(L"1.tmp.new");
    result = MLRenameItemsInArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while renaming item in archive (" << result << ":" << result << ")";
    
    std::vector<DirectoryItem> retValue;
    result = MLListArchive(arch2, retValue, ucallback);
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
    int result = MLAddToArchive(arch2, files, ucallback, false, 1, L"", L"", false, false, exclusionWildcards);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<DirectoryItem> retValue;
    result = MLListArchive(arch2, retValue, ucallback);
    EXPECT_EQ(result, 0) << "Error while listing archive (" << result << ":" << result << ")";
    
    ASSERT_EQ(retValue.size(), 1) << "Wrong number of items in archive";
    ASSERT_EQ(retValue[0].name, L"1.tmp") << "Item has not been excluded";
}

TEST_P(CommonTest, ExtractWithExclusionsWildcards)
{
    int result = MLAddToArchive(arch2, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<std::wstring> exclusionWildcards;
    exclusionWildcards.push_back(L"2.*");
    
    std::vector<std::wstring> files;
    result = MLExtractFromArchive(arch2, archDir3, files, ucallback, L"", L"", exclusionWildcards);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
    
    std::string archDir3C(archDir3.begin(), archDir3.end());
    DIR *dir = opendir(archDir3C.c_str());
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

TEST_P(CommonTest, Delete)
{
    int result = MLAddToArchive(arch2, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    std::vector<std::wstring> files;
    files.push_back(L"1.tmp");
    result = MLDeleteFromArchive(arch2, files, ucallback);
    ASSERT_EQ(result, 0) << "Eerror while deleting from archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, PackingMissingFile)
{
    std::vector<std::wstring> files;
    files.push_back(L"/tmp/missing_file");
    LIB7ZRC result = MLAddToArchive(arch1, files, ucallback);
    ASSERT_EQ(result, ABORT) << "No-error while compressing archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, ExtractMissingFile)
{
    int result = MLAddToArchive(arch2, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    std::vector<std::wstring> files;
    files.push_back(L"missing_file_444");
    result = MLExtractFromArchive(arch2, archDir2, files, ucallback);
    ASSERT_EQ(result, CANTFINDINARCHIVE) << "No-error while extracting archive (" << result << ":" << result << ")";
}

TEST_P(CommonTest, DeleteMissingFile)
{
    int result = MLAddToArchive(arch2, testFiles, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";

    std::vector<std::wstring> files;
    files.push_back(L"missing_file_444");
    result = MLDeleteFromArchive(arch2, files, ucallback);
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
    int result = MLAddToArchive(arch1, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while compressing archive (" << result << ":" << result << ")";
    
    files.clear();
    result = MLExtractFromArchive(arch1, archDir3, files, ucallback);
    ASSERT_EQ(result, 0) << "Error while extracting archive (" << result << ":" << result << ")";
}

class FileNamesEncodingTest : public CommonTest
{
    protected:
        virtual void TearDown()
        {
            remove(localized);
            remove(accented);
            CommonTest::TearDown();
        }

        const char *localized = "/tmp/t1/żółć.txt";
    
        // "e" + combining acute accent, as macOS often gives it
        const char *accented = "/tmp/t1/cafe\xCC\x81.txt";
};

INSTANTIATE_TEST_CASE_P(Formats, FileNamesEncodingTest, ::testing::Values(L"zip", L"lha", L"arj"));

TEST_P(FileNamesEncodingTest, Encoding1)
{
    std::ofstream(localized) << "x";
    std::vector<std::wstring> files = {L"/tmp/t1/żółć.txt"};
    
    ASSERT_EQ(MLAddToArchive(arch1, files, ucallback, false, 5, L"", L"CP852"), 0);
    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(arch1, items, ucallback, L"CP852"), 0);
    ASSERT_EQ(items.size(), 1u);
    ASSERT_TRUE(items[0].name == L"żółć.txt");
}

TEST_P(FileNamesEncodingTest, Encoding2)
{
    std::ofstream(accented) << "x";
    std::vector<std::wstring> files = {L"/tmp/t1/caf\u00E9.txt"};

    ASSERT_EQ(MLAddToArchive(arch1, files, ucallback, false, 5, L"", L"CP850"), 0);
    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(arch1, items, ucallback, L"CP850"), 0);
    ASSERT_EQ(items.size(), 1u);
    ASSERT_TRUE(items[0].name == L"caf\u00E9.txt");
}

class LhaArjSpecialTest : public FileNamesEncodingTest {};
INSTANTIATE_TEST_CASE_P(Formats, LhaArjSpecialTest, ::testing::Values(L"lha", L"arj"));

TEST_P(LhaArjSpecialTest, EncodingRename)
{
    std::ofstream(accented) << "x";
    std::vector<std::wstring> files = {L"/tmp/t1/caf\u00E9.txt"};

    ASSERT_EQ(MLAddToArchive(arch1, files, ucallback, false, 5, L"", L"CP850"), 0);
    
    // the archive holds the CP850 code of the letter
    std::wstring data;
    readFile(std::wstring(arch1.begin(), arch1.end()).c_str(), data);
    
    // a name that the encoding does not have is refused, and the archive stays as it was
    files = {L"caf\u00E9.txt", L"\u65E5\u672C.txt"};
    ASSERT_NE(MLRenameItemsInArchive(arch1, files, ucallback, L"", L"CP850"), 0);
    std::wstring data2;
    readFile(std::wstring(arch1.begin(), arch1.end()).c_str(), data2);
    ASSERT_TRUE(data == data2);
}

TEST_P(LhaArjSpecialTest, ShiftJisFolders)
{
    // in Shift_JIS the second letter ends with the byte 0x5C, like a separator
    const std::wstring name = L"t1/\u65E5\u8868.txt";
    std::vector<std::wstring> files = {archDir1};
    ASSERT_EQ(MLAddToArchive(arch1, files, ucallback, false, 5, L"", L"SHIFT_JIS"), 0);
    files = {L"t1/1.tmp", name};
    ASSERT_EQ(MLRenameItemsInArchive(arch1, files, ucallback, L"", L"SHIFT_JIS"), 0);

    std::vector<DirectoryItem> items;
    ASSERT_EQ(MLListArchive(arch1, items, ucallback, L"SHIFT_JIS"), 0);
    int found = 0;
    for (auto it = items.begin(); it < items.end(); it++)
        if (it->name == name || it->name == L"t1/2.tmp") found++;
    ASSERT_EQ(found, 2);

    // a yen sign has the same code as the separator
    files = {L"t1/2.tmp", L"t1/\u00A5.tmp"};
    ASSERT_NE(MLRenameItemsInArchive(arch1, files, ucallback, L"", L"SHIFT_JIS"), 0);
}

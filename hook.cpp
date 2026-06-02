#include <windows.h>
#include <cstdint>
#include <string>
#include <fstream>
#include <iomanip>
#include <sstream>

std::stringstream g_HexStream;
uint32_t g_CurrentSegmentBase = 0xFFFFFFFF;
uint32_t g_MaxTargetAddress = 0;
bool finished = false;

uint8_t g_RomBuffer[0x80000];

#define FORWARD_EXPORT(FuncName) \
	void* p_##FuncName = nullptr; \
	extern "C" __declspec(dllexport) __attribute__((naked)) void FuncName() { \
		__asm__("jmp *%0" : : "m"(p_##FuncName)); \
	}

#define RESOLVE(hDll, FuncName) \
	p_##FuncName = (void*)GetProcAddress(hDll, #FuncName);

FORWARD_EXPORT(GetCount)
FORWARD_EXPORT(LoadHexFile)
FORWARD_EXPORT(LogStart)
FORWARD_EXPORT(LogStart2)
FORWARD_EXPORT(LogStop)
FORWARD_EXPORT(ReadCodeMemory)
FORWARD_EXPORT(ReadDataMemory)
FORWARD_EXPORT(ReadReg)
FORWARD_EXPORT(SetCallbackFunc)
FORWARD_EXPORT(SetCodeMemoryDefaultCode)
FORWARD_EXPORT(SetCodeMemorySize)
FORWARD_EXPORT(SetDataMemorySize)
FORWARD_EXPORT(SetInterruptTable)
FORWARD_EXPORT(SetMemoryModel)
FORWARD_EXPORT(SetRomWindowSize)
FORWARD_EXPORT(SetWait)
FORWARD_EXPORT(SimReset)
FORWARD_EXPORT(SimStop)
FORWARD_EXPORT(WriteBitDataMemory)
FORWARD_EXPORT(WriteDataMemory)
FORWARD_EXPORT(WriteReg)
FORWARD_EXPORT(SetPeriBCD)

typedef void(__stdcall *WriteCodeMemory_t)(uint32_t targetAddress, uint32_t dataSize, const uint8_t* dataBuffer);
typedef void(*SimStart_t)();

WriteCodeMemory_t O_WriteCodeMemory = nullptr;
SimStart_t O_SimStart = nullptr;

void AppendHexRecord(uint16_t address, uint8_t recordType, const uint8_t* data, size_t length) {
	g_HexStream << ":";
	uint8_t checksum = static_cast<uint8_t>(length) + ((address >> 8) & 0xFF) + (address & 0xFF) + recordType;
	
	g_HexStream << std::hex << std::uppercase << std::setfill('0') 
				<< std::setw(2) << static_cast<int>(length)
				<< std::setw(4) << address 
				<< std::setw(2) << static_cast<int>(recordType);
				
	for (size_t i = 0; i < length; i++) {
		checksum += data[i];
		g_HexStream << std::setw(2) << static_cast<int>(data[i]);
	}
	g_HexStream << std::setw(2) << static_cast<int>(static_cast<uint8_t>((~checksum) + 1)) << "\n";
}


extern "C" __declspec(dllexport) void __stdcall WriteCodeMemory(uint32_t targetAddress, uint32_t dataSize, const uint8_t* dataBuffer) {
	if (!finished && dataBuffer && dataSize > 0) {
		if (targetAddress + dataSize > g_MaxTargetAddress) g_MaxTargetAddress = targetAddress + dataSize;

		if (targetAddress + dataSize <= 0x80000) memcpy(&g_RomBuffer[targetAddress], dataBuffer, dataSize);

		uint32_t remainingSize = dataSize;
		uint32_t currentAddress = targetAddress;
		const uint8_t* currentBufferPtr = dataBuffer;
		
		while (remainingSize > 0) {
			uint32_t targetSegBase = currentAddress & 0xFFFF0000;
			
			if (targetSegBase != g_CurrentSegmentBase) {
				g_CurrentSegmentBase = targetSegBase;
				uint16_t segmentParagraph = static_cast<uint16_t>((g_CurrentSegmentBase >> 4) & 0xFFFF);
				uint8_t segData[2] = { static_cast<uint8_t>((segmentParagraph >> 8) & 0xFF), static_cast<uint8_t>(segmentParagraph & 0xFF) };
				AppendHexRecord(0x0000, 0x02, segData, 2);
			}
			
			uint16_t recordOffset = static_cast<uint16_t>(currentAddress & 0xFFFF);
			uint32_t bytesTillSegmentEnd = 0x10000 - recordOffset;
			uint32_t chunkToWrite = (remainingSize > bytesTillSegmentEnd) ? bytesTillSegmentEnd : remainingSize;
			
			uint32_t subOffset = 0;
			while (subOffset < chunkToWrite) {
				uint32_t lineLength = chunkToWrite - subOffset;
				if (lineLength > 16) lineLength = 16;
				AppendHexRecord(recordOffset + subOffset, 0x00, currentBufferPtr + subOffset, lineLength);
				subOffset += lineLength;
			}
			
			remainingSize -= chunkToWrite; 
			currentAddress += chunkToWrite; 
			currentBufferPtr += chunkToWrite;
		}
	}

	if (O_WriteCodeMemory) O_WriteCodeMemory(targetAddress, dataSize, dataBuffer);
}

extern "C" __declspec(dllexport) void SimStart() {
	if (!finished) {
		AppendHexRecord(0x0000, 0x01, nullptr, 0);

		uint32_t binDumpSize = (g_MaxTargetAddress + 0xFFFF) & 0xFFFF0000;
		
		if (binDumpSize == 0) binDumpSize = 0x10000;
		if (binDumpSize > 0x80000) binDumpSize = 0x80000;

		uint32_t versionOffset = 0x71FEE; 
		
		if (g_MaxTargetAddress < 0x30000) versionOffset = 0x1FFF4;
		else if (g_MaxTargetAddress < 0x70000) versionOffset = 0x3FFEE;

		std::string versionStr = "";
		bool isValidAscii = true;
		
		for (int i = 0; i < 8; ++i) {
			uint8_t c = g_RomBuffer[versionOffset + i];
			if (std::isprint(c) && c != '\0') versionStr += static_cast<char>(c);
			else {
				isValidAscii = false;
				break;
			}
		}

		std::string fileName = (isValidAscii && !versionStr.empty()) ? versionStr : "rom";

		for (char &ch : fileName)
			if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') ch = '_';

		char exePath[MAX_PATH];
		GetModuleFileNameA(NULL, exePath, MAX_PATH);
		std::string pathStr(exePath);
		size_t lastSlash = pathStr.find_last_of("\\/");
		std::string baseDirectory = (lastSlash != std::string::npos) ? pathStr.substr(0, lastSlash + 1) : "";

		std::string hexPath = baseDirectory + fileName + ".hex";
		std::ofstream hexFile(hexPath, std::ios::out | std::ios::trunc);
		if (hexFile.is_open()) { 
			hexFile << g_HexStream.str(); 
			hexFile.close(); 
		}

		std::string binPath = baseDirectory + fileName + ".bin";
		std::ofstream binFile(binPath, std::ios::out | std::ios::binary | std::ios::trunc);
		if (binFile.is_open()) {
			binFile.write(reinterpret_cast<const char*>(g_RomBuffer), binDumpSize);
			binFile.close();
		}

		finished = true;
		MessageBox(NULL, "Dumped", "GG", MB_OK);
	}

	if (O_SimStart) O_SimStart();
}

void InitRealPointers() {
	memset(g_RomBuffer, 0xFF, sizeof(g_RomBuffer));
	
	HMODULE hRealDll = LoadLibraryA("SimU8_.dll");
	if (!hRealDll) return;

	RESOLVE(hRealDll, GetCount);
	RESOLVE(hRealDll, LoadHexFile);
	RESOLVE(hRealDll, LogStart);
	RESOLVE(hRealDll, LogStart2);
	RESOLVE(hRealDll, LogStop);
	RESOLVE(hRealDll, ReadCodeMemory);
	RESOLVE(hRealDll, ReadDataMemory);
	RESOLVE(hRealDll, ReadReg);
	RESOLVE(hRealDll, SetCallbackFunc);
	RESOLVE(hRealDll, SetCodeMemoryDefaultCode);
	RESOLVE(hRealDll, SetCodeMemorySize);
	RESOLVE(hRealDll, SetDataMemorySize);
	RESOLVE(hRealDll, SetInterruptTable);
	RESOLVE(hRealDll, SetMemoryModel);
	RESOLVE(hRealDll, SetRomWindowSize);
	RESOLVE(hRealDll, SetWait);
	RESOLVE(hRealDll, SimReset);
	RESOLVE(hRealDll, SimStop);
	RESOLVE(hRealDll, WriteBitDataMemory);
	RESOLVE(hRealDll, WriteDataMemory);
	RESOLVE(hRealDll, WriteReg);
	RESOLVE(hRealDll, SetPeriBCD);

	O_WriteCodeMemory = (WriteCodeMemory_t)GetProcAddress(hRealDll, "WriteCodeMemory");
	O_SimStart = (SimStart_t)GetProcAddress(hRealDll, "SimStart");
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD fdwReason, LPVOID lpReserved) {
	if (fdwReason == DLL_PROCESS_ATTACH) {
		DisableThreadLibraryCalls(hModule);
		InitRealPointers();
	}
	return TRUE;
}


#include <cstring>
#include "NoFsStorage.hpp"

extern W25Q128Driver _flashDevice;

int8_t NoFsStorage::Init() {
	int8_t res = _flashDevice.W25QxxInit();
	if (res != 1) {
		return RES_FAIL;
	}
	_flashDeviceInfo = GetDeviceInfo();
	//_flashDevice.W25QxxEraseChip();
	if (InitStorageInfo() != RES_OK) {
		return RES_FAIL;
	}
	_isInit = true;
	return RES_OK;
}

w25qxx_t NoFsStorage::GetDeviceInfo() {
	return _flashDevice.GetW25QxxInstance ();
}

int8_t NoFsStorage::InitStorageInfo() {
	//check zero page for some data
	if (_flashDevice.W25QxxIsEmptyPage(STORAGE_INFO_PAGE0, 0) ||
		_flashDevice.W25QxxIsEmptyPage(STORAGE_INFO_PAGE1, 0) ||
		_flashDevice.W25QxxIsEmptyPage(STORAGE_INFO_PAGE2, 0)) {
		_fileStorageInfo = CreateNewStorageInfo();
		WriteStorageInfo(&_fileStorageInfo);
		return RES_OK;
	} 
	//read zero page
	_flashDevice.W25QxxReadPage(_rwxBuffer, STORAGE_INFO_PAGE0, 0, 0);
	_flashDevice.W25QxxReadPage(_rwxBuffer + 256, STORAGE_INFO_PAGE1, 0, 0);
	_flashDevice.W25QxxReadPage(_rwxBuffer + 512, STORAGE_INFO_PAGE2, 0, 0);
	//search header
	uint32_t checkHeader = (_rwxBuffer[0] << 8) | _rwxBuffer[1];
	if (checkHeader != STORAGE_INFO_HEADER) {
		//corrupted or not exist
		_fileStorageInfo = CreateNewStorageInfo();
		WriteStorageInfo(&_fileStorageInfo);
	} else {
		//init storage info with read data
		assert(sizeof(_fileStorageInfo) == MAX_STORAGE_INFO_SIZE);
		memcpy((void*)&_fileStorageInfo, _rwxBuffer, sizeof(StorageStruct_t));
	}
	return RES_OK;
}

StorageStruct_t NoFsStorage::CreateNewStorageInfo() {
	StorageStruct_t info;
	info.header = STORAGE_INFO_HEADER;
	info.memoryRecordedVolume = 0;
	info.filesNumber = 0;
	memset(&info.fAddresses.at(0), 0, sizeof(uint32_t)*MAX_FILES_NUMBER);
	memset(&info.fUIDs.at(0), 0, sizeof(uint32_t)*MAX_FILES_NUMBER);
	memset(&info.fSizes.at(0), 0, sizeof(uint16_t)*MAX_FILES_NUMBER);
	info.cyclesCounter = 0;
	return info;
}

int8_t NoFsStorage::WriteStorageInfo(StorageStruct_t* info) {
	//erase zero sector
	_flashDevice.W25QxxEraseSector(STORAGE_INFO_SECTOR);
	info->cyclesCounter++;
	_flashDevice.W25QxxWritePage((uint8_t*)info, STORAGE_INFO_PAGE0, 0, 0);
	_flashDevice.W25QxxWritePage((uint8_t*)info + 256, STORAGE_INFO_PAGE1, 0, 0);
	_flashDevice.W25QxxWritePage((uint8_t*)info + 512, STORAGE_INFO_PAGE2, 0, 0);
	return RES_OK;
}

int8_t NoFsStorage::StartNewCfgRecord(uint32_t uid, uint16_t cfgRecordSize) {
	_recordSession = StartNewRecordSession(uid, cfgRecordSize);
	return _recordSession.isOpened ? RES_OK : RES_FAIL;
}

int8_t NoFsStorage::WriteCfgRecordNextPart(uint8_t* data, size_t size) {
	if (!_recordSession.isOpened || data == nullptr || size == 0) {
		return RES_FAIL;
	}

	// Защита от записи сверх заявленного размера файла
	if (_recordSession.writtenBytes + size > _recordSession.toBeWrittenBytes) {
		size = _recordSession.toBeWrittenBytes - _recordSession.writtenBytes;
	}

	while (size > 0) {
		uint16_t pageRemaining = _flashDeviceInfo.PageSize - _recordSession.currentPageOffset;
		uint16_t chunk = (size < pageRemaining) ? static_cast<uint16_t>(size) : pageRemaining;

		_flashDevice.W25QxxWritePage(data, _recordSession.currentPage, _recordSession.currentPageOffset, chunk);

		data += chunk;
		size -= chunk;
		_recordSession.currentAddress += chunk;
		_recordSession.currentPageOffset += chunk;
		_recordSession.writtenBytes += chunk;

		if (_recordSession.currentPageOffset >= _flashDeviceInfo.PageSize) {
			_recordSession.currentPage++;
			_recordSession.currentPageOffset = 0;
		}
	}

	uint8_t pagesAtSector = (_flashDeviceInfo.SectorSize / _flashDeviceInfo.PageSize);
	_recordSession.currentSector = (_recordSession.currentPage / pagesAtSector);
	if (_recordSession.currentPage % pagesAtSector) {
		_recordSession.currentSector++;
	}

	if (_recordSession.writtenBytes >= _recordSession.toBeWrittenBytes) {
		CloseRecordSession(&_recordSession);
	}
	return RES_OK;
}

RecordSession_t NoFsStorage::StartNewRecordSession(uint32_t uid, uint16_t cfgRecordSize) {
	RecordSession_t session;
	ResetRecordSession(&session);

	// Проверяем, есть ли свободный слот в таблице каталога
	int freeSlotIdx = -1;
	for (uint8_t i = 0; i < _fileStorageInfo.fUIDs.size(); i++) {
		if (_fileStorageInfo.fUIDs.at(i) == 0) {
			freeSlotIdx = i;
			break;
		}
	}
	if (freeSlotIdx < 0) {
		return session; // session.isOpened == false -> запись не начнётся
	}

	uint16_t neededSectors = (cfgRecordSize / _flashDeviceInfo.SectorSize);
	if (cfgRecordSize % _flashDeviceInfo.SectorSize) {
		neededSectors++;
	}

	// Ищем свободные подряд идущие сектора во Flash
	bool foundSector = false;
	for (uint16_t i = RECORDS_START_SECTOR; i < _flashDeviceInfo.SectorCount; i++) {
		if (_flashDevice.W25QxxIsEmptySector(i, 0) &&
			isEmptySectorsEnoughForRecord((i * _flashDeviceInfo.SectorSize), neededSectors)) {
			session.currentSector = i;
			foundSector = true;
			break;
		}
	}
	if (!foundSector) {
		return session; // Нет свободных секторов
	}
	// Стираем выделенные сектора перед записью, чтобы исключить наложение на старые биты
	for (uint16_t s = session.currentSector; s < session.currentSector + neededSectors; s++) {
		_flashDevice.W25QxxEraseSector(s);
	}
	
	uint8_t pagesAtSector = (_flashDeviceInfo.SectorSize / _flashDeviceInfo.PageSize);
	session.currentPage = (session.currentSector * pagesAtSector);
	session.startAddress = session.currentAddress = _flashDeviceInfo.PageSize * session.currentPage;
	session.toBeWrittenBytes = cfgRecordSize;
	session.currentRecordIndex = static_cast<uint8_t>(freeSlotIdx);
	session.uid = uid; // Храним UID только в RAM-сессии до полного завершения записи!
	session.isOpened = true;

	return session;
}

bool NoFsStorage::isEmptySectorsEnoughForRecord(uint32_t startAddress, uint16_t neededSectors) {
	for (uint16_t i = (startAddress / _flashDeviceInfo.SectorSize); 
		i < (startAddress / _flashDeviceInfo.SectorSize) + neededSectors; i++) {
		if (!_flashDevice.W25QxxIsEmptySector(i, 0)) {
			return false;
		}
	}
	return true;
}

void NoFsStorage::ResetRecordSession(RecordSession_t* session) {
	memset(session, 0, sizeof(RecordSession_t));
	return;
}

void NoFsStorage::CloseRecordSession(RecordSession_t* session) {
	if (!session || !session->isOpened || session->uid == 0) {
		return;
	}

	uint8_t idx = session->currentRecordIndex;
	if (idx < _fileStorageInfo.fUIDs.size()) {
		_fileStorageInfo.fUIDs.at(idx)      = session->uid;
		_fileStorageInfo.fAddresses.at(idx) = session->startAddress;
		_fileStorageInfo.fSizes.at(idx)     = session->writtenBytes;
	}

	_fileStorageInfo.memoryRecordedVolume += session->writtenBytes;
	_fileStorageInfo.filesNumber = GetNumberOfUids();

	WriteStorageInfo(&_fileStorageInfo);
	ResetRecordSession(session);

	if (_onStorageUpdatedCb.is_valid()) {
		_onStorageUpdatedCb();
	}
}

uint16_t NoFsStorage::StartNewCfgRead(uint32_t uid) {
	_readSession = StartNewReadSession(uid);
	return _readSession.toBeReadBytes; //return size of file to be read
}

int8_t NoFsStorage::ReadCfgRecordNextPart(uint8_t* data, size_t size) {
	if(!_readSession.isOpened) {
		return RES_FAIL;
	}
	//check if the rest of file bigger than size
	if(_readSession.toBeReadBytes - _readSession.readBytes < (uint16_t)size) {
		size = (_readSession.toBeReadBytes - _readSession.readBytes);
	}
	_flashDevice.W25QxxReadBytes(data, _readSession.currentAddress, size);
	_readSession.readBytes += size;
	_readSession.currentAddress += size;
	if(_readSession.readBytes == _readSession.toBeReadBytes) {
		CloseReadSession(&_readSession);
	}
	return RES_OK;
}

ReadSession_t NoFsStorage::StartNewReadSession(uint32_t uid) {
	ReadSession_t session;
	ResetReadSession(&session);
	for (uint8_t i = 0; i < _fileStorageInfo.fUIDs.size(); i++) {
		if(_fileStorageInfo.fUIDs.at(i) == uid) {
			session.currentRecordIndex = i;
			session.startAddress = session.currentAddress = _fileStorageInfo.fAddresses.at(i);
			session.toBeReadBytes = _fileStorageInfo.fSizes.at(i);
			break;
		}
	}
	session.isOpened = true;
	return session;
}

void NoFsStorage::ResetReadSession(ReadSession_t* session) {
	memset(session, 0, sizeof(ReadSession_t));
	return;
}

void NoFsStorage::CloseReadSession(ReadSession_t* session) {
	session->isOpened = false;
	return;
}

int8_t NoFsStorage::DeleteRecord(uint32_t uid) {
	uint32_t uidsCount = GetNumberOfUids();
	if (uid == 0 || uidsCount == 0) {
		return RES_FAIL;
	}
	uint8_t slotIndex = GetIndexOfUid(uid);
	if (slotIndex >= uidsCount || _fileStorageInfo.fUIDs.at(slotIndex) != uid) {
		return RES_FAIL;
	}

	_deleteSession = StartNewDeleteSession(uid);

	// Стираем сектора Flash только если у записи валидные адрес и размер
	if (_deleteSession.startAddress != 0 && _deleteSession.startSector != 0 &&
		_deleteSession.endSector > _deleteSession.startSector && _deleteSession.recordSize != 0) {
		for (uint16_t i = _deleteSession.startSector; i < _deleteSession.endSector; i++) {
			_flashDevice.W25QxxEraseSector(i);
		}
	}

	// Вычитаем размер из общего объёма (с защитой от переполнения беззнакового uint32_t!)
	if (_fileStorageInfo.memoryRecordedVolume >= _deleteSession.recordSize) {
		_fileStorageInfo.memoryRecordedVolume -= _deleteSession.recordSize;
	} else {
		_fileStorageInfo.memoryRecordedVolume = 0;
	}

	// Сдвигаем массивы информации о файлах
	for (uint32_t i = slotIndex; i + 1 < uidsCount; ++i) {
		_fileStorageInfo.fUIDs.at(i)      = _fileStorageInfo.fUIDs.at(i + 1);
		_fileStorageInfo.fAddresses.at(i) = _fileStorageInfo.fAddresses.at(i + 1);
		_fileStorageInfo.fSizes.at(i)     = _fileStorageInfo.fSizes.at(i + 1);
	}

	// Обнуляем хвост
	uint32_t lastIdx = uidsCount - 1;
	_fileStorageInfo.fUIDs.at(lastIdx)      = 0;
	_fileStorageInfo.fAddresses.at(lastIdx) = 0;
	_fileStorageInfo.fSizes.at(lastIdx)     = 0;

	_fileStorageInfo.filesNumber = GetNumberOfUids();
	WriteStorageInfo(&_fileStorageInfo);
	ResetDeleteSession(&_deleteSession);

	if (_onStorageUpdatedCb.is_valid()) {
		_onStorageUpdatedCb();
	}
	return RES_OK;
}

DeleteRecordSession_t NoFsStorage::StartNewDeleteSession(uint32_t uid) {
	DeleteRecordSession_t session;
	ResetDeleteSession(&session);
	for (uint8_t i = 0; i < _fileStorageInfo.fUIDs.size(); i++) {
		if(uid == _fileStorageInfo.fUIDs.at(i)) {
			session.currentRecordIndex = i;
			break;
		}
	}
	session.startAddress = _fileStorageInfo.fAddresses.at(session.currentRecordIndex);
	session.recordSize = _fileStorageInfo.fSizes.at(session.currentRecordIndex);
	session.startSector = (session.startAddress / _flashDeviceInfo.SectorSize);
	session.endSector = ((session.startAddress + session.recordSize) / _flashDeviceInfo.SectorSize);
	if ((session.startAddress + session.recordSize) % _flashDeviceInfo.SectorSize) {
		session.endSector++;
	}
	session.isOpened = true;
	return session;
}

void NoFsStorage::ResetDeleteSession(DeleteRecordSession_t* session) {
	memset(session, 0, sizeof(DeleteRecordSession_t));
	return;
}

uint8_t NoFsStorage::GetCarNameCode(uint32_t uid) {
	uint32_t fAddr = _fileStorageInfo.fAddresses.at(GetIndexOfUid(uid));
	uint8_t carCode = 0;
	_flashDevice.W25QxxReadBytes(&carCode, fAddr, CAR_NAME_CODE_SIZE);
	return carCode;
}

etl::array<std::string, MAX_FILES_NUMBER> NoFsStorage::GetCarNames() {
		etl::array<std::string, MAX_FILES_NUMBER> carNames;
		for (uint8_t i = 0; i < GetNumberOfUids(); i++) {
			carNames.at(i) = GetCarName(_fileStorageInfo.fUIDs.at(i));
		}
		return carNames;
	}

std::string NoFsStorage::GetCarName(uint32_t fileUid) {
	uint32_t fAddr = _fileStorageInfo.fAddresses.at(GetIndexOfUid(fileUid));
	uint8_t carCode = 0;
	_flashDevice.W25QxxReadBytes(&carCode, fAddr, CAR_NAME_CODE_SIZE);
	return _carModelCodeStorage.GetBrand(carCode);
}

void NoFsStorage::GetCarModelName(uint32_t uid, char* data) {
	uint32_t fAddr = _fileStorageInfo.fAddresses.at(GetIndexOfUid(uid));
	_flashDevice.W25QxxReadBytes((uint8_t*)data, fAddr + 1, CAR_MODEL_NAME_SIZE);
	return;
}

uint32_t NoFsStorage::GetUidByIndex(uint8_t idx) {
	return _fileStorageInfo.fUIDs.at(idx);
}

uint8_t NoFsStorage::GetIndexOfUid(uint32_t fileUid) {
	uint8_t fIndex = 0;
	for (uint8_t i = 0; i < MAX_FILES_NUMBER; i++) {
		if (_fileStorageInfo.fUIDs.at(i) == fileUid) {
			fIndex = i;
			break;
		}
	}
	return fIndex;
}

uint8_t NoFsStorage::GetNumberOfUids() {
	uint8_t number = 0;
	for (uint8_t i = 0; i < MAX_FILES_NUMBER; i++) {
		if (_fileStorageInfo.fUIDs.at(i) != 0) {
			number +=1;
		}
		else {
			break;
		}
	}
	return number;
}

etl::array<uint32_t, MAX_FILES_NUMBER> NoFsStorage::GetFileUids() {
	return this -> _fileStorageInfo.fUIDs;
}

bool NoFsStorage::IsUniqueUid(uint32_t uid) {
	uint8_t uidsNum = GetNumberOfUids();
	for (auto i = 0; i < uidsNum; i++) {
		if (uid == GetUidByIndex(i)) {
			return false;
		}
	}
	return true;
}

bool NoFsStorage::PrepareFilesSlotData() {
	uint8_t uidsNumber = GetNumberOfUids();
	if (uidsNumber == 0) {
		return false;
	}
	_fileSlots.fuidsNumber = uidsNumber;
	for (auto i = 0; i < uidsNumber; i++) {
		_fileSlots.fuids.at(i) = _fileStorageInfo.fUIDs.at(i);
	}
	return true;
}

uint8_t NoFsStorage::GetCarNameBySlotIndex(uint8_t idx) {
	return GetCarNameCode(_fileSlots.fuids.at(idx));
} 

void NoFsStorage::GetCarModelNameBySlotIndex(uint8_t idx, char* buf) {
	GetCarModelName(_fileSlots.fuids.at(idx), buf);
	return;
}

bool NoFsStorage::IsInit() {
	return _isInit;
}
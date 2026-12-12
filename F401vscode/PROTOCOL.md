# ECU Emulator Studio — протокол обмена и формат данных

Краткая спецификация связки **ПК-конфигуратор (Electron + HTML/JS)** ↔ **эмулятор ЭБУ (STM32 + FreeRTOS + ETL + W25Q128)**.

## 1. Архитектура

| Сторона | Ключевые файлы и модули |
| :--- | :--- |
| ПК | `main.js`, `preload.js`, `index.html`, `renderer.js`, `pids.js`, `vehicles.js` |
| МК | `usbd_cdc_if.c`, `ExternInstances.c`, `CDCProtocolTransceiver.{hpp,cpp}`, `NoFsStorage`, `LcdExplorer` |

- Транспорт: USB CDC (COM-порт), по умолчанию `115200` 8N1.
- Многобайтовые числа в протоколе и `.bin`: **Big-Endian**.
- Стартовый байт всех кадров: `0xAA`.

## 2. Управляющие кадры

| Назначение | Кадр (HEX) | Ожидаемый ответ |
| :--- | :--- | :--- |
| Проверка связи (ping) | `AA 00 06` | `AA 00 06` |
| Подтверждение (OK / ACK) | `AA 00 06` | — |
| Отказ / занят (Fail) | `AA FF 06` | — |
| Разрыв соединения | `AA FF 06` | `AA 00 06` (OK) или `AA FF 06` (занят, не закрывать порт) |
| Вход в чтение каталога Flash | `AA BB 06` | `AA 00 06` |
| Следующий слот каталога | `AA B1 06` | `17Б` дескриптор или `AA 00 06` (конец списка) |
| Выбор слота для выгрузки | `AA B2 SlotH SlotL 06` | `8Б` заголовок файла (`AA CC ...`) |
| Удаление слота | `AA B3 SlotH SlotL 06` | `AA 00 06` (OK) или `AA FF 06` (ошибка / занят) |

## 3. Передача файла (оба направления)

### Заголовок файла (`8` байт)

| Смещение | Размер | Значение |
| :--- | :--- | :--- |
| `0` | `1` | `0xAA` |
| `1` | `1` | `0xCC` |
| `2..3` | `2` | `fileSize` (`uint16` BE) |
| `4` | `1` | `0x40` (`64` байта — полный размер кадра) |
| `5..6` | `2` | `totalPackets = ceil(fileSize / 60)` (`uint16` BE) |
| `7` | `1` | `0x00` (резерв) |

### Кадр данных (`64` байта)

| Смещение | Размер | Значение |
| :--- | :--- | :--- |
| `0` | `1` | `0xAA` |
| `1..2` | `2` | `packetIndex`, начиная с `0` (`uint16` BE) |
| `3..62` | `60` | Полезные данные файла (хвост добивается `0x00`) |
| `63` | `1` | `0x00` (резерв) |

### Порядок обмена

- **ПК → МК:** ПК шлёт `8Б` заголовок → ждёт `AA 00 06` → шлёт кадры `0..N-1` по `64Б`, ожидая `AA 00 06` после каждого.
- **МК → ПК:** после `AA B2 SlotH SlotL 06` МК шлёт `8Б` заголовок → ПК отвечает `AA 00 06` → на каждый `AA 00 06` от ПК МК отдаёт следующий `64Б` кадр → после последнего кадра ПК шлёт финальный `AA 00 06`.

## 4. Дескриптор слота каталога (`17` байт)

Ответ МК на `AA B1 06`, пока слоты не кончились:

| Смещение | Размер | Поле |
| :--- | :--- | :--- |
| `0` | `1` | `0xAA` |
| `1` | `1` | `makeCode` |
| `2..9` | `8` | `model` (ASCII, справа добивка пробелами `0x20`) |
| `10..13` | `4` | `uid` (`uint32` BE) |
| `14..16` | `3` | `reserved` |

На стороне МК `SlotDescriptor` объявлять с `__attribute__((packed))`, иначе ARM GCC вставит выравнивание перед `uid`.

## 5. Формат `.bin`

### Заголовок (`11` байт)

| Смещение | Размер | Поле |
| :--- | :--- | :--- |
| `0` | `1` | `makeCode` |
| `1..8` | `8` | `model` (ASCII, обрезка до `8` символов, справа добивка `0x20`) |
| `9` | `1` | `serviceId` (`0x01` = OBD-II Service 01) |
| `10` | `1` | `pidCount` (`uint8`) |

### Записи PID (подряд, по возрастанию номера)

| Смещение в записи | Размер | Поле |
| :--- | :--- | :--- |
| `0..1` | `2` | `pid` (`uint16` BE; для Service 01 старший байт `0x00`) |
| `2` | `1` | `len` — длина значения в байтах |
| `3 .. 3+len-1` | `len` | Сырое значение (числа в BE) |

CRC в конце файла пока не добавляется.

## 6. Коды марок (`vehicles.js`)

| Код | Марка / группа |
| :--- | :--- |
| `0x01` | VAG (VW / Skoda / Audi) |
| `0x02` | Ford |
| `0x03` | Lada (VAZ) |
| `0x04` | Hyundai / Kia |
| `0x05` | Toyota / Lexus |
| `0x06` | Renault / Nissan / Mitsu |
| `0x07` | GM (Chevrolet / Opel) |
| `0x08` | Mazda |
| `0x09` | Chery / Omoda / Exeed |
| `0x0A` | Geely |
| `0x0B` | Haval / Great Wall |
| `0x0C` | Changan |
| `0xFF` | Generic OBD-II |

## 7. Карта состояний `CDCProtocolTransceiver`

| `ReceiveMode` | Условие входа | Что принимает | Выход / переход |
| :--- | :--- | :--- | :--- |
| `DEFAULT` | Старт, отключение, конец обмена | `AA 00 06`, `AA FF 06`, `AA CC ...`, `AA BB 06` | `RECEIVING_IN_PROGRESS` или `UPLOAD_CATALOG` |
| `RECEIVING_IN_PROGRESS` | Валидный `8Б` заголовок `AA CC ...` | Кадры `64Б` (`0..totalPackets-1`) или `AA FF 06` | `DEFAULT` после последнего кадра, ошибки или `AA FF 06` |
| `UPLOAD_CATALOG` | `AA BB 06` | `AA B1 06` или `AA B2 SlotH SlotL 06` | `UPLOAD_FILE` по `AA B2 ...`, `DEFAULT` при ошибке |
| `UPLOAD_FILE` | Валидный слот в `AA B2 ...` | `AA 00 06` (выдаёт следующий кадр `64Б`) | `DEFAULT` после финального `AA 00 06` или ошибки |

### Маппинг в `GetStateOfTheStateMachine()` для `LcdExplorer`

| Внутреннее состояние | Возвращаемый `CDCState` |
| :--- | :--- |
| `connected == false` | `CDCFree` |
| `connected == true`, `DEFAULT` | `CDCCommandAwaiting` |
| `connected == true`, `RECEIVING_IN_PROGRESS` | `CDCFileReceiving` |
| `connected == true`, `UPLOAD_CATALOG` | `CDCFilesInfoTransmitting` |
| `connected == true`, `UPLOAD_FILE` | `CDCFileTransmitting` |

`TRANSFER_START` в `ReceiveMode` оставлен как резерв: разбор `AA CC ...` идёт прямо из `DEFAULT`.

## 8. Формат `.json`

```json
{
  "vehicle": {
    "makeCode": 2,
    "makeName": "Ford",
    "model": "Focus"
  },
  "pids": {
    "pid = 0x05": 130,
    "pid = 0x0C": 3400
  }
}
```

Загрузчик понимает и старый плоский формат без `vehicle`.

## 9. Память и UI на стороне МК (`NoFsStorage` / `LcdExplorer`)

- Сектор `0` (`0..4095`) W25Q128 хранит таблицу файлов; `uid` генерируется на МК при `StartNewCfgRecord(uid, fileSize)`.
- Смещения в теле файла: `makeCode` на `fAddr + 0`, `model` на `fAddr + 1`.
- Граница слотов: проверять `slotIndex >= uidsNumber` (не `slotIndex > uidsNumber - 1`).
- Коллбэк обновления экрана (`etl::delegate<void()>`) дёргать в `CloseRecordSession` после `WriteStorageInfo` и `ResetRecordSession`, а не в `WriteStorageInfo`.
- Очереди `etl::queue` защищать `taskENTER_CRITICAL_FROM_ISR` в `CDC_Receive_FS` и `taskENTER_CRITICAL` в задачах FreeRTOS.
## Команды управления каталогом конфигураций (`0xBx`)

Перед работой со слотами во внешней памяти `W25Q128` хост переводит приёмопередатчик МК в состояние `UPLOAD_CATALOG`:

| Направление | Кадр (HEX) | Описание | Ожидаемый ответ |
| :--- | :--- | :--- | :--- |
| ПК → МК | `AA BB 06` | Вход в режим чтения каталога Flash (`UPLOAD_CATALOG`) | `AA 00 06` |
| ПК → МК | `AA B1 06` | Запрос дескриптора следующего слота (`17 Б`) | `AA <Make> <Model[8]> <UID[4]> <Rsv[3]>` или `AA 00 06` (конец списка) |
| ПК → МК | `AA B2 SlotH SlotL 06` | Выбор слота `SlotIndex` (Big-Endian) для выгрузки `.bin` | `AA CC <SizeH> <SizeL> 40 <PktH> <PktL> 00` или `AA FF 06` |
| ПК → МК | `AA B3 SlotH SlotL 06` | Удаление слота `SlotIndex` (Big-Endian) из Flash и сжатие таблицы | `AA 00 06` (успех, автомат возвращается в `DEFAULT`) или `AA FF 06` |

### Примечания по реализации `0xB3` (удаление слота)
* **Сжатие таблицы в секторе `0` (`W25Q128`):** при удалении слота `slotIndex` физически стирается сектор данных файла, после чего элементы массивов `fUIDs` и `fAddresses` сдвигаются влево (`slotIndex .. uidsCount - 2`), а освободившийся хвостовой элемент обнуляется (`0`).
* **Перечитка каталога на стороне ПК:** после получения `AA 00 06` на команду `0xB3` конфигуратор (`ECU Emulator Studio`) обязан заново запросить весь список через `AA BB 06` → `AA B1 06`, так как индексы оставшихся слотов сдвинулись на `-1`.
* **Запись страниц `W25Q128`:** при поблочной записи файла в `NoFsStorage::WriteCfgRecordNextPart` в `W25QxxWritePage` передаётся точное число записываемых байт (`validBytes` / `pageRemainingSize`), а не `0` (передача `0` в драйвере `w25qxx` записывает все 256 байт из RAM-буфера, что затирает последующие байты страницы нулями).

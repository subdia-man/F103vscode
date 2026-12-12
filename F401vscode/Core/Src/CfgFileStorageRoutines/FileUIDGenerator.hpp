#ifndef FILE_UID_GENERATOR_H
#define FILE_UID_GENERATOR_H

#include <cstdint>
#include "main.h"
#include "alglibmisc.h"
#include "ap.h"

class FileUIDGenerator {
	uint32_t _counter = 0;

public:
	FileUIDGenerator() {}
	~FileUIDGenerator() {}

	uint32_t GetNewUid() {
		_counter++;
		uint32_t x = static_cast<uint32_t>(alglib_impl::ae_rand())
		           ^ HAL_GetTick()
		           ^ (SysTick->VAL << 11)
		           ^ (_counter * 0x9E3779B9U);

		// Перемешивание битов (MurmurHash3 32-bit finalizer) для равномерного распределения
		x ^= x >> 16;
		x *= 0x85EBCA6BU;
		x ^= x >> 13;
		x *= 0xC2B2AE35U;
		x ^= x >> 16;

		return (x == 0) ? 1U : x;
	}
};

#endif
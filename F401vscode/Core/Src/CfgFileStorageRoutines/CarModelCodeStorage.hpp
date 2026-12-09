
#include "etl/array.h"
#include "etl/string.h"
#include "etl/map.h"

#define FERRARI_CODE 					0x00
#define VAG_CODE						0x01
#define FORD_CODE 						0x02
#define LADA_CODE						0x03
#define HUNDAI_KIA_CODE					0x04
#define TOYOTA_LEXUS_CODE				0x05
#define RENAULT_NISSAN_MITSU_CODE		0x06
#define CHEVROLET_OPEL_CODE				0x07
#define MAZDA_CODE						0x08
#define CHERY_OMODA_EXEED_CODE			0x09
#define GEELY_CODE						0x0A
#define HAVAL_GREAT_WALL_CODE			0x0B
#define CHANGAN_CODE					0x0C
#define GENERIC_CODE					0xFF


class CarModelCodeStorage {

	etl::map<uint8_t, std::string, 20> _brands;

public:

	CarModelCodeStorage() {
		this -> Init();
	}

	~CarModelCodeStorage(){}

	std::string GetBrand(uint8_t code) {
		auto it = _brands.find(code);
		if (it != _brands.end()) {
    		return it->second;
		}
		else return "Unknown";
	}

private:

	void Init() {
		_brands = {
    		etl::pair <uint8_t, std::string> (FERRARI_CODE, "Ferrari"),
    		etl::pair <uint8_t, std::string> (VAG_CODE, "VAG"),
    		etl::pair <uint8_t, std::string> (FORD_CODE, "Ford"),
    		etl::pair <uint8_t, std::string> (LADA_CODE, "Lada"),
    		etl::pair <uint8_t, std::string> (HUNDAI_KIA_CODE, "Hundai_Kia"),
    		etl::pair <uint8_t, std::string> (TOYOTA_LEXUS_CODE, "Toyota_Lexus"),
    		etl::pair <uint8_t, std::string> (RENAULT_NISSAN_MITSU_CODE, "Renault_Nissan_Mitsu"),
    		etl::pair <uint8_t, std::string> (CHEVROLET_OPEL_CODE, "Chevrolet_Opel"),
    		etl::pair <uint8_t, std::string> (MAZDA_CODE, "Mazda"),
    		etl::pair <uint8_t, std::string> (CHERY_OMODA_EXEED_CODE, "Chery_Omoda_Exeed"),
    		etl::pair <uint8_t, std::string> (GEELY_CODE, "Geely"),
    		etl::pair <uint8_t, std::string> (HAVAL_GREAT_WALL_CODE, "Haval_GreatWall"),
    		etl::pair <uint8_t, std::string> (CHANGAN_CODE, "Changan"),
    		etl::pair <uint8_t, std::string> (GENERIC_CODE, "Generic"),
		};
	}
	
};
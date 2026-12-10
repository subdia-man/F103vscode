#ifndef OBT_BT_GATEWAY_HPP
#define OBT_BT_GATEWAY_HPP

#include "HC06BTDriver.hpp"

class ObdBtGateway {

	HC06BTDriver* _btDriver;

public:

	ObdBtGateway(HC06BTDriver& btDriver) : _btDriver(&btDriver) {}
	~ObdBtGateway() {}
	
};

#endif /* OBT_BT_GATEWAY_HPP */
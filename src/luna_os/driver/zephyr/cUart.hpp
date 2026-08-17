/* 
 * File:   cUart.h
 * Author: skoda
 *
 * Created on 1. Juni 2023, 12:44
 */

#ifndef CUART_H
#define	CUART_H

//#include "../../Tools/tools.h"
#include "luna_os/core/cBuffer.tpp"
#include <zephyr/kernel.h> 

/**
 * @class cUART_Bus
 */
class cUART_Bus;

namespace nsLunaPLC
{
	
	namespace nsCommunicationBuffer
	{
		enum class ecPrintFError: uint8_t
		{
			noErr,
			conBufferRunout,
			txBufferRunout,
			txDeviceNotReady,
		};
		
	
		class cUART
		{
			private:
				cBuffer<uint8_t>		rx;
				cBuffer<uint8_t>		tx;
				
				const struct device		*zephyre_uart_dev = nullptr;
				
				static void 			 irqCallback(const struct device* dev, void* user_data);
				
				void 					 onIrq();

				void 					 handleTxIrq();

				void 					 handleRxIrq();

				ecPrintFError 			 sendHex(const void* object, size_t lenth);

			public:
				bool 					 setup(const struct device* _zephyre_uart_dev, uint8_t *rx_buffer, uint16_t size_rx_buffer, uint8_t *tx_buffer, uint16_t size_tx_buffer);
				
				/**
				 * Kicks the UART backend to continue pending data transfer.
				 *
				 * This function is intended to wake up or restart interrupt-driven transfer
				 * processing after data has been added to the software buffers. In the current
				 * implementation this mainly means enabling the TX interrupt when the transmit
				 * ring buffer contains pending data.
				 *
				 * The actual data transfer is performed inside the UART interrupt callback.
				 * This function does not write directly to the hardware FIFO. It only ensures
				 * that the backend gets a chance to continue transmission.
				 *
				 * It is safe to call this function periodically, for example from a 1 ms task,
				 * or directly after writing data into the TX buffer. Calling it while no data is
				 * pending should have no side effects.
				 */
				void					 kick();
			
				ecPrintFError			 printf(char* buffer,  uint16_t buffer_size, const char* text, ...);
				
				ecPrintFError	 		 send_char(char buffer);

				/**
				 * Holt ein empfangenes ASCII-Zeichen aus dem RX-FIFO.
				 *
				 * @param ascii  Zeiger auf das Ziel, in das das gepoppte Zeichen
				 *               geschrieben wird. Ist der Puffer leer, wird *ascii
				 *               nicht veraendert.
				 *
				 * @return Anzahl der nach diesem pop() noch im RX-Puffer
				 *         verbleibenden Zeichen (0 = Puffer leer).
				 */
				bool				 	 pop_char(char* ascii);
				
				uint16_t				 rx_resived_bytes() const;

				void 					 sendBinary(uint8_t payload, uint16_t lenght);
				
				ecPrintFError			 sendHex(const float t_float) { return this->sendHex(static_cast<const void*>(&t_float), sizeof(t_float)); };
				ecPrintFError			 sendHex(const uint32_t t_uint32) { return this->sendHex(static_cast<const void*>(&t_uint32), sizeof(t_uint32)); };
				ecPrintFError			 sendHex(const uint64_t t_uint64) { return this->sendHex(static_cast<const void*>(&t_uint64), sizeof(t_uint64)); };
		};
	};

}

#endif	/* CUART_H */

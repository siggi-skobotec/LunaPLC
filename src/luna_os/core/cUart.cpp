/**
 * cUart.cpp
 *
 * @date    15.06.2023
 * @author  Siegurt Skoda
 */

#include "cUart.hpp"
#include "cBuffer.tpp"


#include <zephyr/kernel.h> 
#include <zephyr/drivers/uart.h>


#include <cstdarg>
#include <cstdint>

#include <zephyr/device.h>
#include <zephyr/sys/cbprintf.h>


bool nsLunaRTOS::nsCommunicationBuffer::cUART::setup(
	 const struct device* _zephyre_uart_dev,
	 uint8_t *rx_buffer,
	 uint16_t size_rx_buffer,
	 uint8_t *tx_buffer,
	 uint16_t size_tx_buffer)
 {
	this->zephyre_uart_dev = _zephyre_uart_dev;
	
	this->rx.setup(size_rx_buffer, rx_buffer);
	this->tx.setup(size_tx_buffer, tx_buffer);
	
	if (!device_is_ready(this->zephyre_uart_dev))
	{
	    return false;
	}

	const int ret = uart_irq_callback_user_data_set(
	    this->zephyre_uart_dev,
	    &nsLunaRTOS::nsCommunicationBuffer::cUART::irqCallback,
	    this
	);

	if (ret != 0)
	{
	    return false;
	}

	uart_irq_tx_disable(this->zephyre_uart_dev);
	uart_irq_rx_disable(this->zephyre_uart_dev);

	// RX soll im Gegensatz zu TX dauerhaft aktiv sein, damit nichts verpasst wird.
	uart_irq_rx_enable(this->zephyre_uart_dev);

	return true;
}
	 


void nsLunaRTOS::nsCommunicationBuffer::cUART::kick()
{
    if (!this->tx.isEmpty())
	{
        uart_irq_tx_enable(this->zephyre_uart_dev);
    }
}


void nsLunaRTOS::nsCommunicationBuffer::cUART::irqCallback(const struct device* dev, void* user_data)
{
    nsLunaRTOS::nsCommunicationBuffer::cUART* self = static_cast<nsLunaRTOS::nsCommunicationBuffer::cUART*>(user_data);
    self->onIrq();
}


void nsLunaRTOS::nsCommunicationBuffer::cUART::onIrq()
{
	uart_irq_update(this->zephyre_uart_dev);
	
	while (uart_irq_is_pending(this->zephyre_uart_dev))
	{
		if (uart_irq_rx_ready(this->zephyre_uart_dev))
		{
			this->handleRxIrq();
		}
		else if (uart_irq_tx_ready(this->zephyre_uart_dev))
		{
			this->handleTxIrq();
		}
		else
		{
			break;
		}
	}//while
}

void nsLunaRTOS::nsCommunicationBuffer::cUART::handleTxIrq()
{
	while ((uart_irq_tx_ready(this->zephyre_uart_dev) > 0) && (!this->tx.isEmpty()))
	{
		uint8_t c = this->tx.peek();
		const int sent = uart_fifo_fill(this->zephyre_uart_dev, &c, 1);
		
		if (sent > 0)
        {
            this->tx.pop();
        }
		else
        {
            break;
        }//if..else
	}//while
	if(this->tx.isEmpty())
	{
		uart_irq_tx_disable(this->zephyre_uart_dev);
	}
}// void hanleTxIrq()	


void nsLunaRTOS::nsCommunicationBuffer::cUART::handleRxIrq()
{
	uint8_t c;

	while (uart_irq_rx_ready(this->zephyre_uart_dev) > 0)
	{
		const int received = uart_fifo_read(this->zephyre_uart_dev, &c, 1);

		if (received > 0)
		{
			if (this->rx.get_free_size() > 0)
			{
				this->rx.push(c);
			}
			//else: RX-Puffer voll -> Byte wird verworfen (Overflow).
			//      Optional: Fehler-/Overflow-Zaehler hier einbauen.
		}
		else
		{
			break;
		}
	}//while
}// void handleRxIrq()


bool nsLunaRTOS::nsCommunicationBuffer::cUART::pop_char(char* ascii)
{
	if (this->rx.isEmpty())
	{
		return false;
	}

	if (ascii != nullptr)
	{
		*ascii = static_cast<char>(this->rx.peek());
		this->rx.pop();
	}

	return true;
}

uint16_t nsLunaRTOS::nsCommunicationBuffer::cUART::rx_resived_bytes() const
{
	return this->rx.get_used_size();
}


nsLunaRTOS::nsCommunicationBuffer::ecPrintFError
nsLunaRTOS::nsCommunicationBuffer::cUART::printf(
    char* buffer,
    uint16_t buffer_size,
    const char* text,
    ...
)
{
	if ((this->zephyre_uart_dev == nullptr) ||
	     (!device_is_ready(this->zephyre_uart_dev)))
	 {
	     return ecPrintFError::txDeviceNotReady;
	 }

	 if ((buffer == nullptr) || (buffer_size == 0u) || (text == nullptr))
	 {
	     return ecPrintFError::conBufferRunout;
	 }

	 va_list args;
	 va_start(args, text);

	 const int required_chars =  vsnprintf(
	     buffer,
	     static_cast<size_t>(buffer_size),
	     text,
	     args
	 );

	 va_end(args);

	 if (required_chars < 0)
	 {
	     /*
	      * Zephyr/cbprintf can theoretically report formatting errors.
	      * Your enum currently has no dedicated format-error value, so this is
	      * treated as conversion-buffer failure.
	      */
	     return ecPrintFError::conBufferRunout;
	 }

	 /*
	  * required_chars is the number of characters that would have been written,
	  * excluding the terminating '\0'.
	  *
	  * If required_chars >= buffer_size, the output was truncated.
	  */
	 if (static_cast<uint16_t>(required_chars) >= buffer_size)
	 {
	     return ecPrintFError::conBufferRunout;
	 }

	 const uint16_t output_size = static_cast<uint16_t>(required_chars);

	 if (output_size == 0u)
	 {
	     return ecPrintFError::noErr;
	 }

	 if (this->tx.get_free_size() < output_size)
	 {
	     return ecPrintFError::txBufferRunout;
	 }

	 const uint8_t* data = reinterpret_cast<const uint8_t*>(buffer);

	 for (uint16_t i = 0u; i < output_size; i++)
	 {
	     this->tx.push(data[i]);
	 }

	 this->kick();

	 return ecPrintFError::noErr;	
}


nsLunaRTOS::nsCommunicationBuffer::ecPrintFError
nsLunaRTOS::nsCommunicationBuffer::cUART::send_char(char buffer)
{
	 if (this->tx.get_free_size() < 1)
	 {
	     return ecPrintFError::txBufferRunout;
	 }

     this->tx.push(buffer);

	 this->kick();

	 return ecPrintFError::noErr;	
}

nsLunaRTOS::nsCommunicationBuffer::ecPrintFError
nsLunaRTOS::nsCommunicationBuffer::cUART::sendHex(const void* object, size_t length)
{
	const auto* raw = static_cast<const uint8_t*>(object);
	static const char hex[] = "0123456789ABCDEF";

	if (this->tx.get_free_size() < (2u * length))   // Alles-oder-nichts
	{
	    return ecPrintFError::txBufferRunout;
	}
	
	for (uint16_t i = 0; i < length; ++i)  
	{
		this->tx.push(hex[(raw[i] >> (1 * 4)) & 0xF]);
	    this->tx.push(hex[ raw[i]             & 0xF]);
	}//for
	
	this->kick();                                   // nur EINMAL am Ende
	return ecPrintFError::noErr;	
}


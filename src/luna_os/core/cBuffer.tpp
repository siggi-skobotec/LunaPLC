/* 
 * File:   cQueue.h
 * Author: skoda
 *
 * Created on 1. Juni 2023, 08:36
 */
#ifndef CQUEUE_H
#define	CQUEUE_H

#include <stdint.h>
#include <stdlib.h>

#include <zephyr/kernel.h> 

template<typename T>
class cBuffer {
public:
    volatile uint16_t pointer_in;    // nur vom Producer (Thread) geschrieben
    volatile uint16_t pointer_out;   // nur vom Consumer (ISR) geschrieben
    uint16_t size;                   // nutzbar: size - 1
    T* array = nullptr;

    void setup(uint16_t s, T* buf)
	{
		size = s;
		array = buf;
		clear();
	}

    // Nur aufrufen, wenn beide Seiten ruhen (z. B. in setup) – NIE aus push/pop/isEmpty
    void clear() { pointer_in = 0; pointer_out = 0; }

    bool isEmpty() const
	{
		return pointer_in == pointer_out;
	}   // keine Seiteneffekte!

    uint16_t get_used_size() const
	{
        uint16_t in = pointer_in, out = pointer_out;
        return (in >= out) ? (uint16_t)(in - out)
                           : (uint16_t)(size - out + in);
    }
    
	
	uint16_t get_free_size() const { return (uint16_t)(size - 1u - get_used_size()); }

    // Producer-Kontext
    int16_t push(T e)
	{
        uint16_t in   = pointer_in;
        uint16_t next = in + 1u;
        if (next >= size) next = 0;
        if (next == pointer_out) return -1;   // voll
        array[in] = e;
        __DMB();                              // Daten sichtbar vor Index-Update
        pointer_in = next;                    // erst jetzt "veröffentlichen"
        return (int16_t)get_free_size();
    }

    // Consumer-Kontext
    T pop()
	{
        uint16_t out = pointer_out;
        if (out == pointer_in) return 0;      // leer
        T c = array[out];
        uint16_t next = out + 1u;
        if (next >= size) next = 0;
        __DMB();
        pointer_out = next;
        return c;
    }

    T peek() const
	{
        if (pointer_out == pointer_in) return 0;
        return array[pointer_out];            // verändert pointer_out nicht mehr
    }
};
#endif	/* CQUEUE_H */

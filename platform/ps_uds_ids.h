/* Conexion directa 3DS <-> Wii U (UDS): lo que las dos consolas deben tener igual. */
#pragma once
#define PS_UDS_UNIQUE 0x0F8E7u                    /* identificador del titulo para la red (20 bits) */
#define PS_UDS_WLANCOMM ((PS_UDS_UNIQUE << 8) | 0x10) /* el id que arma la Wii U (su log: CreateNetwork id 00F8E710); el 3DS usa el mismo */
#define PS_UDS_ID8 1
#define PS_UDS_DATACH 1
#define PS_UDS_PASS "PokeStadium Link 1"

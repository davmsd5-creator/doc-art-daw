/* Réglages de fabrication de LAME 3.100 pour DOC ART STUDIO (remplace le « configure » d'origine).
   LAME : encodeur MP3 sous licence LGPL (voir COPYING), sources d'origine non modifiées. */
#ifndef DOCART_LAME_CONFIG_H
#define DOCART_LAME_CONFIG_H

#define STDC_HEADERS 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_ERRNO_H 1
#define HAVE_LIMITS_H 1
#define HAVE_MEMCPY 1
#define HAVE_STRCHR 1
#define PACKAGE "lame"
#define VERSION "3.100"

typedef float ieee754_float32_t;

#endif

/*=============================================================================
	unshield_config.h: libunshield's configuration (vendor/unshield), which
	its own build would write from unshield_config.h.in.
=============================================================================*/

#define HAVE_INTTYPES_H 1
#define HAVE_STDBOOL_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#ifndef _WIN32
#define HAVE_STRINGS_H 1
#define HAVE_UNISTD_H 1
#endif

#define PACKAGE "unshield"
#define PACKAGE_BUGREPORT ""
#define PACKAGE_NAME "unshield"
#define PACKAGE_STRING "unshield 1.6.2"
#define PACKAGE_TARNAME "unshield"
#define PACKAGE_URL ""
#define PACKAGE_VERSION "1.6.2"
#define VERSION "1.6.2"
#define SIZE_FORMAT "zu"

// MD5 comes from md5/md5.h, which is ours (Hash.cpp), not OpenSSL.
#define USE_OUR_OWN_MD5 1

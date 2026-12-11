## Process this file with automake to produce Makefile.in

if TRE_AGREP
agrep_dirs = src doc
else
agrep_dirs =
endif

SUBDIRS = include lib $(agrep_dirs) tests utils po m4

EXTRA_DIST = \
	LICENSE \
	windows/tre-config.h \
	windows/config.h \
	windows/tre.vcxproj \
	windows/tre.sln \
	windows/retest.vcxproj \
	windows/test-str-source.vcxproj \
	python/tre-python.c \
	python/setup.py \
	python/example.py

ACLOCAL_AMFLAGS = -I m4
AC_CONFIG_AUX_DIR = utils

pkgconfigdir = $(libdir)/pkgconfig
pkgconfig_DATA = tre.pc

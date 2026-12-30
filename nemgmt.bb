#
# nemgmt: libnemgmt.a plus the sample server and client (UDP 3388 / 3399) and the menu app
# cmdline (UDP 3400) over the client API.
#
# The recipe builds the source tree it sits in (externalsrc): keep this file at the top
# of the nemgmt tree, next to Makefile.
#
# PetaLinux: copy the whole nemgmt tree to
#   <project>/project-spec/meta-user/recipes-apps/nemgmt/
# add  IMAGE_INSTALL:append = " nemgmt"  to project-spec/meta-user/conf/petalinuxbsp.conf
# (or CONFIG_nemgmt in user-rootfsconfig), then:
#
#   petalinux-build -c nemgmt
#
# The menu app is its own package, nemgmt-cmdline, for the board that controls the server:
# add it the same way, IMAGE_INSTALL:append = " nemgmt-cmdline". The public headers go to
# the -dev package (${includedir}/nemgmt).
#
#
# Plain Yocto: put the tree in a layer as recipes-apps/nemgmt/, add
# IMAGE_INSTALL:append = " nemgmt"  to local.conf or the image recipe, then: bitbake nemgmt
#
# Written for PetaLinux 2022.1 (Yocto 3.4 honister) and later (":append", "FILES:${PN}").
# Older releases: write "_append" and "FILES_${PN}" instead.
#
SUMMARY = "nemgmt client/server framework with its sample server and client"
DESCRIPTION = "C++17 framework for client/server applications: worker event loops, \
commands, UDP/FIFO messaging, peer management, firmware update, performance counters."
SECTION = "apps"

# The repository has no licence file.
LICENSE = "CLOSED"

PV = "1.0"

# Source: the tree this recipe file sits in. Nothing is fetched.
# To build a tree somewhere else, set NEMGMT_SRC to its full path (no "~").
NEMGMT_SRC ?= "${THISDIR}"
inherit externalsrc
EXTERNALSRC = "${NEMGMT_SRC}"
# The Makefiles build in the source tree: no out-of-tree build.
# Parallel make is fine: in the top Makefile client and server wait for platform.
EXTERNALSRC_BUILD = "${NEMGMT_SRC}"

# Makefile.inc sets its own compiler and archiver, so the cross tools are given on the
# command line (they win over the assignments in Makefile.inc and reach the sub-makes).
# CXXFLAGS is NOT overridden: the Makefiles append to it ("CXXFLAGS += -lnemgmt").
# ${CXX} already carries the sysroot and the tuning flags of the machine.
# ${DEBUG_PREFIX_MAP} rides on CXX for the same reason: it rewrites the build paths that
# the debug information would otherwise keep (QA warning "buildpaths" on the -dbg and
# -staticdev packages).
EXTRA_OEMAKE = "\
    'CXX=${CXX} ${DEBUG_PREFIX_MAP}' \
    'AR=${AR}' \
    'CXXLDFLAG=-lpthread ${LDFLAGS}' \
"

# The objects live in the source tree, so objects left there by another compiler
# (a host build copied along with the sources, an older toolchain) would be linked as
# they are. Remove them whenever the recipe is configured.
do_configure() {
	oe_runmake clean
}

do_compile() {
	oe_runmake
}

PACKAGES =+ "${PN}-cmdline"

do_install() {
	# Programs. The Makefiles name them "server" and "client"; installed under clearer names.
	install -d ${D}${bindir}
	install -m 0755 ${S}/server/server ${D}${bindir}/nemgmt-server
	install -m 0755 ${S}/client/client ${D}${bindir}/nemgmt-client

	install -m 0755 ${S}/cmdline/cmdline ${D}${bindir}/nemgmt-cmdline

	# Sample configuration. Before use, edit for the target: [log] file, [fwupdate] dir, and the
	# board addresses in [network] (without them every program stays on 127.0.0.1).
	install -d ${D}${sysconfdir}/nemgmt
	install -m 0644 ${S}/server/server.ini ${D}${sysconfdir}/nemgmt/server.ini
	install -m 0644 ${S}/client/client.ini ${D}${sysconfdir}/nemgmt/client.ini
	install -m 0644 ${S}/cmdline/cmdline.ini ${D}${sysconfdir}/nemgmt/cmdline.ini

	# Public headers of the client API, for the -dev package.
	install -d ${D}${includedir}/nemgmt
	install -m 0644 ${S}/include/nemgmt_api.h ${S}/include/nemgmt_define.h \
		${S}/include/nemgmt_version.h ${D}${includedir}/nemgmt/

	# Static library, for the -staticdev package.
	install -d ${D}${libdir}
	install -m 0644 ${S}/lib/libnemgmt.a ${D}${libdir}/libnemgmt.a
}

FILES:${PN}-cmdline = "${bindir}/nemgmt-cmdline ${sysconfdir}/nemgmt/cmdline.ini"
CONFFILES:${PN}-cmdline = "${sysconfdir}/nemgmt/cmdline.ini"
FILES:${PN} += "${sysconfdir}/nemgmt/server.ini ${sysconfdir}/nemgmt/client.ini"
CONFFILES:${PN} += "\
    ${sysconfdir}/nemgmt/server.ini \
    ${sysconfdir}/nemgmt/client.ini \
"

# Run on the target:
#   nemgmt-server /etc/nemgmt/server.ini
#   nemgmt-client /etc/nemgmt/client.ini
#   nemgmt-client /etc/nemgmt/client.ini --fw <image file> <version>
#   nemgmt-cmdline -c /etc/nemgmt/cmdline.ini

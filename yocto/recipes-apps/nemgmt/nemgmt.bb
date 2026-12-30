#
# nemgmt: libnemgmt.a plus the sample server and client (UDP 3388 / 3399).
#
# Yocto: copy this directory into a layer, e.g. meta-<yours>/recipes-apps/nemgmt/,
# add  IMAGE_INSTALL:append = " nemgmt"  to local.conf or the image recipe, then:
#   bitbake nemgmt
#
# PetaLinux: copy this directory to
#   <project>/project-spec/meta-user/recipes-apps/nemgmt/
# add  IMAGE_INSTALL:append = " nemgmt"  to project-spec/meta-user/conf/petalinuxbsp.conf
# (or CONFIG_nemgmt in user-rootfsconfig), then:
#   petalinux-build -c nemgmt
#
# Written for the override syntax of Yocto 3.4 (honister) / PetaLinux 2022.1 and later
# (":append", "FILES:${PN}"). Older releases: write "_append" and "FILES_${PN}" instead.
#
SUMMARY = "nemgmt client/server framework with its sample server and client"
DESCRIPTION = "C++17 framework for client/server applications: worker event loops, \
commands, UDP/FIFO messaging, peer management, firmware update, performance counters."
SECTION = "apps"

# The repository has no licence file.
LICENSE = "CLOSED"

# Source: the git repository, branch main. Only pushed commits are visible to the build.
# SET THIS to the real repository address before building (the project has no remote yet).
NEMGMT_GIT_URI ?= "git://CHANGE-ME.invalid/nemgmt.git;protocol=https;branch=main"
SRC_URI = "${NEMGMT_GIT_URI}"
# Pin a commit for a reproducible image; AUTOREV takes the head of the branch at every build.
SRCREV = "${AUTOREV}"
PV = "1.0+git${SRCPV}"
# Yocto 5.1 (styhead) and later unpack git sources to ${UNPACKDIR}/git: change this line there.
S = "${WORKDIR}/git"

# To build a local checkout instead of the git repository, comment
# NEMGMT_GIT_URI/SRC_URI/SRCREV/PV/S above and use:
#   inherit externalsrc
#   EXTERNALSRC = "/path/to/nemgmt"
#   EXTERNALSRC_BUILD = "/path/to/nemgmt"

# The Makefiles build in the source tree: no out-of-tree build.
# Parallel make is fine: in the top Makefile client and server wait for platform.
B = "${S}"

# Makefile.inc sets its own compiler and archiver, so the cross tools are given on the
# command line (they win over the assignments in Makefile.inc and reach the sub-makes).
# CXXFLAGS is NOT overridden: the Makefiles append to it ("CXXFLAGS += -lnemgmt").
# ${CXX} already carries the sysroot and the tuning flags of the machine.
EXTRA_OEMAKE = "\
    'CXX=${CXX}' \
    'AR=${AR}' \
    'CXXLDFLAG=-lpthread ${LDFLAGS}' \
"

do_compile() {
	oe_runmake
}

do_install() {
	# Programs. The Makefiles name them "server" and "client"; installed under clearer names.
	install -d ${D}${bindir}
	install -m 0755 ${S}/server/server ${D}${bindir}/nemgmt-server
	install -m 0755 ${S}/client/client ${D}${bindir}/nemgmt-client

	# Sample configuration. Edit [log] file and [fwupdate] dir for the target before use.
	install -d ${D}${sysconfdir}/nemgmt
	install -m 0644 ${S}/server/server.ini ${D}${sysconfdir}/nemgmt/server.ini
	install -m 0644 ${S}/client/client.ini ${D}${sysconfdir}/nemgmt/client.ini

	# Static library, for the -staticdev package.
	install -d ${D}${libdir}
	install -m 0644 ${S}/lib/libnemgmt.a ${D}${libdir}/libnemgmt.a
}

FILES:${PN} += "${sysconfdir}/nemgmt"
CONFFILES:${PN} += "\
    ${sysconfdir}/nemgmt/server.ini \
    ${sysconfdir}/nemgmt/client.ini \
"

# Run on the target:
#   nemgmt-server /etc/nemgmt/server.ini
#   nemgmt-client /etc/nemgmt/client.ini
#   nemgmt-client /etc/nemgmt/client.ini --fw <image file> <version>

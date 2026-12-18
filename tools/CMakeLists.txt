PROJECT("mixipgw_tools")
CMAKE_MINIMUM_REQUIRED(VERSION 3.0)

## LIST( APPEND CMAKE_CXX_FLAGS "-std=c++11 ${CMAKE_CXX_FLAGS} -g -Wno-deprecated-declarations -D__WITHOUT_ECM__")
LIST( APPEND CMAKE_CXX_FLAGS "-std=c++11 ${CMAKE_CXX_FLAGS} -g -Wno-deprecated-declarations ")
SET(CMAKE_C_FLAGS_DEBUG "-Wall -g -O0")
SET(BOOST_ROOT "/usr/local/share/")
SET(STANDALONE_BINLOG TRUE)


MESSAGE("SRC : ${CMAKE_SOURCE_DIR}")

# database : trilogy (mysql sources / mysql client libraries are not required)
IF(NOT TRILOGY_SRC_DIR)
    SET(TRILOGY_SRC_DIR "${CMAKE_SOURCE_DIR}/../deps/trilogy/")
ENDIF()
## for openssl (used by trilogy)
IF(OPENSSL_DIR)
    INCLUDE_DIRECTORIES("${OPENSSL_DIR}/include/")
    LINK_DIRECTORIES("${OPENSSL_DIR}/lib/")
ENDIF()
INCLUDE_DIRECTORIES("/usr/local/share/include/")
INCLUDE_DIRECTORIES("inc")
FIND_PACKAGE(PkgConfig REQUIRED)



SET(__DATAPLANE_DEBUG_, ON)

if (__DEBUG__)
  MESSAGE("debug on")
  SET(__DEBUG__, ON)
else()
  MESSAGE("debug off")
endif()

OPTION(TEST "Build all tests." ON)

SUBDIRS(src/lib)
SUBDIRS(src/lib_db)
SUBDIRS(src/lib_lookup)
SUBDIRS(src/lib_srv)
SUBDIRS(src/mod/mod_sgw)
SUBDIRS(src/mod/mod_radius)
SUBDIRS(src/mod/mod_diameter)

ENABLE_TESTING()

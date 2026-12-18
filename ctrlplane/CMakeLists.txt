cmake_minimum_required(VERSION 3.1)
SET(PRJ mixi-pgw-cplane)
PROJECT(${PRJ})
ADD_DEFINITIONS(-DVERSION="1.00")

# database : trilogy (mysql sources / mysql client libraries are not required)
IF(NOT TRILOGY_SRC_DIR)
    SET(TRILOGY_SRC_DIR "${CMAKE_SOURCE_DIR}/../deps/trilogy/")
ENDIF()
INCLUDE_DIRECTORIES("${TRILOGY_SRC_DIR}/inc/")
## for openssl (used by trilogy)
IF(OPENSSL_DIR)
    INCLUDE_DIRECTORIES("${OPENSSL_DIR}/include/")
    LINK_DIRECTORIES("${OPENSSL_DIR}/lib/")
ENDIF()

LINK_DIRECTORIES("/usr/local/lib/")
INCLUDE_DIRECTORIES("/usr/local/include/")
INCLUDE_DIRECTORIES("./inc/")


FILE(GLOB PGW_SOURCES ./src/pgw/*.c)
FILE(GLOB PGW_EVT_SOURCES ./src/pgw/event/*.c)
FILE(GLOB CMN_SOURCES ./src/cmn/*.c)
FILE(GLOB NODE_SOURCES ./src/node/*.c)
FILE(GLOB DB_SOURCES ./src/db/*.c)
FILE(GLOB PKT_SOURCES ./src/pkt/*.c)
FILE(GLOB TRILOGY_SOURCES ${TRILOGY_SRC_DIR}/src/*.c ${TRILOGY_SRC_DIR}/src/vendor/*.c)

LIST(REMOVE_ITEM DB_SOURCES "${CMAKE_SOURCE_DIR}/./src/db/driver_sqlite3.c")
LIST(REMOVE_ITEM CMN_SOURCES "${CMAKE_SOURCE_DIR}/./src/cmn/instances.c")


ADD_EXECUTABLE(
    ${PRJ}
    ${PGW_SOURCES}
    ${PGW_EVT_SOURCES}
    ${CMN_SOURCES}
    ${NODE_SOURCES}
    ${DB_SOURCES}
    ${PKT_SOURCES}
    ${TRILOGY_SOURCES}
)
TARGET_LINK_LIBRARIES(${PRJ} z)
TARGET_LINK_LIBRARIES(${PRJ} dl)
TARGET_LINK_LIBRARIES(${PRJ} rt)
TARGET_LINK_LIBRARIES(${PRJ} pthread)
TARGET_LINK_LIBRARIES(${PRJ} event)
TARGET_LINK_LIBRARIES(${PRJ} event_pthreads)
TARGET_LINK_LIBRARIES(${PRJ} ssl)
TARGET_LINK_LIBRARIES(${PRJ} crypto)


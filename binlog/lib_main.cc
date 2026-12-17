#include "binlog.h"

#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
// stl
#include <string>
#include <vector>
#include <stdexcept>

// binlog protocol client : trilogy (no mysql sources/libraries are required)
extern "C" {
#include "trilogy.h"
}

#ifndef MIN
    #define MIN(a,b) (a<b?a:b)
#endif

namespace MIXIBINLOG {
    // binlog event types (same values as mysql binary_log::Log_event_type)
    enum {
        ROTATE_EVENT = 4,
        FORMAT_DESCRIPTION_EVENT = 15,
        TABLE_MAP_EVENT = 19,
        WRITE_ROWS_EVENT = 30,
        UPDATE_ROWS_EVENT = 31,
        DELETE_ROWS_EVENT = 32,
        TRANSACTION_PAYLOAD_EVENT = 40
    };
    // column types (same values as mysql enum_field_types)
    enum {
        COL_TYPE_FLOAT = 4,
        COL_TYPE_DOUBLE = 5,
        COL_TYPE_TIMESTAMP = 7,
        COL_TYPE_LONGLONG = 8,
        COL_TYPE_VARCHAR = 15,
        COL_TYPE_BIT = 16,
        COL_TYPE_TIMESTAMP2 = 17,
        COL_TYPE_DATETIME2 = 18,
        COL_TYPE_TIME2 = 19,
        COL_TYPE_JSON = 245,
        COL_TYPE_NEWDECIMAL = 246,
        COL_TYPE_ENUM = 247,
        COL_TYPE_SET = 248,
        COL_TYPE_TINY_BLOB = 249,
        COL_TYPE_MEDIUM_BLOB = 250,
        COL_TYPE_LONG_BLOB = 251,
        COL_TYPE_BLOB = 252,
        COL_TYPE_VAR_STRING = 253,
        COL_TYPE_STRING = 254,
        COL_TYPE_GEOMETRY = 255
    };
    enum {
        BINLOG_PACKET_HEADER_LEN = 20,      // response code(1) + common event header(19)
        BINLOG_RESPONSE_OK = 0x00,
        ROWS_HEADER_LEN_V2 = 10,
        TABLE_ID_SHORT_HEADER_LEN = 6,
        EVENT_BUFFER_LEN = (64*1024)
    };

    // event data, and read offset
    typedef struct event_data {
        const uint8_t*  data;
        size_t          len;
        size_t          offset;
    } event_data_t;

    // table map event
    typedef struct table_map_event {
        bool                    valid;
        std::string             tblname;
        std::vector<uint8_t>    column_types;
        std::vector<uint16_t>   column_metadata;
    } table_map_event_t;

    // address of current offset, and increment offset.
    // (throw when the event is shorter than expected)
    static inline const uint8_t* incr_addr(event_data_t* ev, size_t len) {
        if ((ev->len - ev->offset) < len) {
            throw std::runtime_error("malformed binlog event");
        }
        const uint8_t* ret = ev->data + ev->offset;
        ev->offset += len;
        return(ret);
    }
    // little endian unsigned integer
    static inline uint64_t int_incr_addr(event_data_t* ev, size_t len) {
        const uint8_t* p = incr_addr(ev, len);
        uint64_t ret = 0;
        for (size_t n = 0; n < len; n++) {
            ret |= ((uint64_t)p[n]) << (8 * n);
        }
        return(ret);
    }
    // packed integer
    static inline uint64_t packed_int_incr_addr(event_data_t* ev) {
        const uint8_t fsb = *incr_addr(ev, 1);
        if (fsb < 251) { return(fsb); }
        if (fsb == 252) { return(int_incr_addr(ev, 2)); }
        if (fsb == 253) { return(int_incr_addr(ev, 3)); }
        if (fsb == 254) { return(int_incr_addr(ev, 8)); }
        throw std::runtime_error("malformed binlog event(packed integer)");
    }
    // count of bits in column bitmap
    static inline size_t bitmap_bits_set(const uint8_t* bitmap, size_t width) {
        size_t ret = 0;
        for (size_t n = 0; n < width; n++) {
            if (bitmap[n / 8] & (1 << (n & 7))) { ret ++; }
        }
        return(ret);
    }
    static inline bool bitmap_is_set(const uint8_t* bitmap, size_t n) {
        return((bitmap[n / 8] & (1 << (n & 7))) != 0);
    }
    // size of metadata by column type, in table map event
    static inline size_t metadata_len(uint8_t type) {
        switch(type) {
        case COL_TYPE_FLOAT:
        case COL_TYPE_DOUBLE:
        case COL_TYPE_TIMESTAMP2:
        case COL_TYPE_DATETIME2:
        case COL_TYPE_TIME2:
        case COL_TYPE_JSON:
        case COL_TYPE_TINY_BLOB:
        case COL_TYPE_MEDIUM_BLOB:
        case COL_TYPE_LONG_BLOB:
        case COL_TYPE_BLOB:
        case COL_TYPE_GEOMETRY:
            return(1);
        case COL_TYPE_VARCHAR:
        case COL_TYPE_BIT:
        case COL_TYPE_NEWDECIMAL:
        case COL_TYPE_ENUM:
        case COL_TYPE_SET:
        case COL_TYPE_VAR_STRING:
        case COL_TYPE_STRING:
            return(2);
        default:
            return(0);
        }
    }
};// namespace MIXIBINLOG
//
namespace MIXIBINLOG {
    //
    class EventImpl: public Event {
    public:
        EventImpl(
            const char* table,
            const char* host,
            const char* user,
            const char* pwd,
            const char* binlogfile,
            unsigned long long binlogpos
        );
        virtual ~EventImpl();
    public:
        virtual int Read(Notify* pnotify, void* data) override;
    public:
        int Connect(
            const char* table,
            const char* host,
            const char* user,
            const char* pwd,
            const char* binlogfile,
            unsigned long long binlogpos
        );
        int DisConnect(void);
    private:
        // receive 1 event(blocking)
        void Receive(trilogy_binlog_event_t* binlog_event, event_data_t* ev);
        size_t PostHeaderLen(int type) const;
        void ParseFormatDescription(event_data_t* ev);
        void ParseTableMap(event_data_t* ev);
        void ParseRows(int type, event_data_t* ev, Notify* pnotify, void* data);
        void ParseRowImage(int type, event_data_t* ev, const uint8_t* cols, size_t width, Notify* pnotify, void* data);
    private:
        trilogy_conn_t conn_;
        bool connected_;
        bool des_ev_;
        std::vector<uint8_t> post_header_len_;
        table_map_event_t tbl_ev_;
        std::string table_;
        std::vector<uint8_t> buffer_;
    };
};
// interface implement.
int
MIXIBINLOG::Event::CreateEvent(
    const char* table,
    const char* host,
    const char* user,
    const char* pwd,
    const char* binlogfile,
    unsigned long long binlogpos,
    Event** ppevent
)
{
    (*ppevent) = new EventImpl(
        table,
        host,
        user,
        pwd,
        binlogfile,
        binlogpos
    );
    return(0);
}
//
int
MIXIBINLOG::Event::ReleaseEvent(
    Event** ppevent
)
{
    if (*ppevent) {
        delete (EventImpl*)(*ppevent);
    }
    *ppevent = NULL;
    return(0);
}
// ---------------------
// Event Implementaion.
//
MIXIBINLOG::EventImpl::EventImpl(
    const char* table,
    const char* host,
    const char* user,
    const char* pwd,
    const char* binlogfile,
    unsigned long long binlogpos
):
    connected_(false),
    des_ev_(false)
{
    tbl_ev_.valid = false;
    Connect(
        table,
        host,
        user,
        pwd,
        binlogfile,
        binlogpos
    );
}
//
MIXIBINLOG::EventImpl::~EventImpl()
{
    DisConnect();
}
//
int
MIXIBINLOG::EventImpl::Connect(
    const char* table,
    const char* host,
    const char* user,
    const char* pwd,
    const char* binlogfile,
    unsigned long long binlogpos
)
{
    static const char sql[] = "SET @master_binlog_checksum='NONE', @source_binlog_checksum = 'NONE'";
    trilogy_sockopt_t opt;
    uint64_t column_count = 0;
    std::string file(binlogfile?binlogfile:"");
    std::vector<uint8_t> req;
    int err;

    table_ = table?table:"";
    buffer_.resize(EVENT_BUFFER_LEN);
    //
    if (trilogy_init(&conn_) < 0) {
        throw std::runtime_error("failed. trilogy_init");
    }
    connected_ = true;
    // connect to server.
    // (without ssl : the user must be identified with mysql_native_password)
    memset(&opt, 0, sizeof(opt));
    opt.hostname = (char*)host;
    opt.port = 3306;
    opt.username = (char*)user;
    opt.password = (char*)pwd;
    opt.password_len = pwd?strlen(pwd):0;
    if (trilogy_connect(&conn_, &opt) < 0) {
        throw std::runtime_error("failed. trilogy_connect");
    }
    if (trilogy_query(&conn_, sql, strlen(sql), &column_count) < 0) {
        throw std::runtime_error("trilogy_query master_binlog_checksum NONE");
    }
    // binlog dump request : position(4), flags(2), server id(4), file name
    const uint32_t position = (uint32_t)binlogpos;
    const uint16_t flags = 0;
    const uint32_t server_id = 1;
    for (size_t n = 0; n < sizeof(position); n++) { req.push_back((uint8_t)(position >> (8 * n))); }
    for (size_t n = 0; n < sizeof(flags); n++) { req.push_back((uint8_t)(flags >> (8 * n))); }
    for (size_t n = 0; n < sizeof(server_id); n++) { req.push_back((uint8_t)(server_id >> (8 * n))); }
    req.insert(req.end(), file.begin(), file.end());
    //
    err = trilogy_binlog_dump(&conn_, (const char*)req.data(), req.size());
    while (err == TRILOGY_AGAIN) {
        if ((err = trilogy_sock_wait_write(conn_.socket)) < 0) { break; }
        err = trilogy_flush_writes(&conn_);
    }
    if (err < 0) {
        throw std::runtime_error("trilogy_binlog_dump");
    }
    return(0);
}
//
int
MIXIBINLOG::EventImpl::DisConnect(void)
{
    if (connected_) {
        trilogy_free(&conn_);
    }
    connected_ = false;
    return(0);
}
// receive 1 event(blocking)
void
MIXIBINLOG::EventImpl::Receive(
    trilogy_binlog_event_t* binlog_event,
    event_data_t* ev
)
{
    int err;
    memset(binlog_event, 0, sizeof(*binlog_event));
    binlog_event->data = buffer_.data();
    binlog_event->data_len = buffer_.size();
    //
    while ((err = trilogy_binlog_dump_recv(&conn_, binlog_event)) == TRILOGY_AGAIN) {
        if ((err = trilogy_sock_wait_read(conn_.socket)) < 0) { break; }
    }
    const size_t packet_len = conn_.packet_buffer.len;
    if (err == TRILOGY_EXTRA_DATA_IN_PACKET) {
        // event is larger than buffer => parse same packet again with extended buffer.
        buffer_.resize(packet_len);
        binlog_event->data = buffer_.data();
        binlog_event->data_len = buffer_.size();
        err = trilogy_parse_binlog_event_packet(conn_.packet_buffer.buff, packet_len, binlog_event);
    } else if (err == TRILOGY_ERR &&
        packet_len == BINLOG_PACKET_HEADER_LEN &&
        conn_.packet_buffer.buff[0] == BINLOG_RESPONSE_OK) {
        // event without data(header only)
        binlog_event->event_type = conn_.packet_buffer.buff[5];
        err = TRILOGY_OK;
    }
    if (err < 0) {
        throw std::runtime_error(std::string("trilogy_binlog_dump_recv : ") + trilogy_error(err));
    }
    if (binlog_event->response_code != BINLOG_RESPONSE_OK) {
        throw std::runtime_error("trilogy_binlog_dump_recv : error response from server");
    }
    ev->data = binlog_event->data;
    ev->len = (packet_len - BINLOG_PACKET_HEADER_LEN);
    ev->offset = 0;
}
//
size_t
MIXIBINLOG::EventImpl::PostHeaderLen(
    int type
) const
{
    if (type < 1 || (size_t)type > post_header_len_.size()) {
        throw std::runtime_error("malformed binlog event(post header length)");
    }
    return(post_header_len_[type - 1]);
}
// format description event
void
MIXIBINLOG::EventImpl::ParseFormatDescription(
    event_data_t* ev
)
{
    /*
    +=====================================+
    | event  | binlog_version   19 : 2    | = 4
    | data   +----------------------------+
    |        | server_version   21 : 50   |
    |        +----------------------------+
    |        | create_timestamp 71 : 4    |
    |        +----------------------------+
    |        | header_length    75 : 1    |
    |        +----------------------------+
    |        | post-header      76 : n    | = array of n bytes, one byte
    |        | lengths for all            |   per event type that the
    |        | event types                |   server knows about
    +=====================================+
    */
    incr_addr(ev, 2 + 50 + 4 + 1);
    const size_t remain = (ev->len - ev->offset);
    const uint8_t* post_header_len = incr_addr(ev, remain);
    post_header_len_.assign(post_header_len, post_header_len + remain);
    des_ev_ = true;
}
// table map event
void
MIXIBINLOG::EventImpl::ParseTableMap(
    event_data_t* ev
)
{
    table_map_event_t tbl;
    tbl.valid = false;
    // table id, flags
    incr_addr(ev, PostHeaderLen(TABLE_MAP_EVENT) == TABLE_ID_SHORT_HEADER_LEN?4:6);
    incr_addr(ev, 2);
    // database name, table name (null terminated)
    const size_t dbname_len = (size_t)int_incr_addr(ev, 1);
    incr_addr(ev, dbname_len + 1);
    const size_t tblname_len = (size_t)int_incr_addr(ev, 1);
    const uint8_t* tblname = incr_addr(ev, tblname_len + 1);
    tbl.tblname.assign((const char*)tblname, tblname_len);
    // column types
    const size_t column_count = (size_t)packed_int_incr_addr(ev);
    const uint8_t* column_types = incr_addr(ev, column_count);
    tbl.column_types.assign(column_types, column_types + column_count);
    // metadata of columns
    event_data_t meta;
    meta.len = (size_t)packed_int_incr_addr(ev);
    meta.data = incr_addr(ev, meta.len);
    meta.offset = 0;
    for (size_t n = 0; n < column_count; n++) {
        tbl.column_metadata.push_back((uint16_t)int_incr_addr(&meta, metadata_len(tbl.column_types[n])));
    }
    tbl.valid = true;
    tbl_ev_ = tbl;
}
// 1 row image : null bitmap, values of columns
void
MIXIBINLOG::EventImpl::ParseRowImage(
    int type,
    event_data_t* ev,
    const uint8_t* cols,
    size_t width,
    Notify* pnotify,
    void* data
)
{
    char txt[256] = {0};
    size_t length;
    size_t present = 0;
    const uint8_t* nulls = incr_addr(ev, (bitmap_bits_set(cols, width) + 7) / 8);
    //
    for (size_t i = 0; i < tbl_ev_.column_types.size(); i++) {
        if (i >= width || !bitmap_is_set(cols, i)) { continue; }
        // null column has no value in row image.
        if (bitmap_is_set(nulls, present++)) { continue; }
        //
        switch(tbl_ev_.column_types[i]) {
        case COL_TYPE_LONGLONG:
            // numeric value
            pnotify->OnNotify(type, i, Notify::TYPE_NUMERIC, (void*)incr_addr(ev, 8), 8, data);
            break;
        case COL_TYPE_TIMESTAMP:
            incr_addr(ev, 4);
            break;
        case COL_TYPE_TIMESTAMP2:
            // seconds(4) + fractional seconds by metadata
            incr_addr(ev, 4 + (tbl_ev_.column_metadata[i] + 1) / 2);
            break;
        case COL_TYPE_VARCHAR:
        case COL_TYPE_VAR_STRING:
            if (tbl_ev_.column_metadata[i] >= 256) {
                throw std::runtime_error("not support above 256 bytes(varchar)");
            }
            length = (size_t)int_incr_addr(ev, 1);
            memset(txt, 0, sizeof(txt));
            memcpy(txt, incr_addr(ev, length), MIN(sizeof(txt) -1, length));
            // string value
            pnotify->OnNotify(type, i, Notify::TYPE_TEXT, txt, strlen(txt), data);
            break;
        default:
            throw std::runtime_error("not support type");
            break;
        }
    }
}
// rows event(write, update, delete)
void
MIXIBINLOG::EventImpl::ParseRows(
    int type,
    event_data_t* ev,
    Notify* pnotify,
    void* data
)
{
    /*
    +-------------------------------------------------------+
    | Event Type | Cols_before_image | Cols_after_image     |
    +-------------------------------------------------------+
    |  DELETE    |   Deleted row     |    NULL              |
    |  INSERT    |   NULL            |    Inserted row      |
    |  UPDATE    |   Old     row     |    Updated row       |
    +-------------------------------------------------------+
    */
    const size_t post_header_len = PostHeaderLen(type);
    const uint8_t* cols_ai = NULL;
    // table id, flags
    incr_addr(ev, post_header_len == TABLE_ID_SHORT_HEADER_LEN?4:6);
    incr_addr(ev, 2);
    // extra data
    if (post_header_len == ROWS_HEADER_LEN_V2) {
        const size_t extra_len = (size_t)int_incr_addr(ev, 2);
        if (extra_len < 2) {
            throw std::runtime_error("malformed binlog event(rows extra data)");
        }
        incr_addr(ev, extra_len - 2);
    }
    // columns bitmap
    const size_t width = (size_t)packed_int_incr_addr(ev);
    const uint8_t* cols = incr_addr(ev, (width + 7) / 8);
    if (type == UPDATE_ROWS_EVENT) {
        cols_ai = incr_addr(ev, (width + 7) / 8);
    }
    if (!pnotify || ev->offset >= ev->len) {
        return;
    }
    // first row
    ParseRowImage(type, ev, cols, width, pnotify, data);
    if (type == UPDATE_ROWS_EVENT) {
        ParseRowImage(type, ev, cols_ai, width, pnotify, data);
    }
}
//
int
MIXIBINLOG::EventImpl::Read(
    Notify* pnotify,
    void* data
)
{
    trilogy_binlog_event_t binlog_event;
    event_data_t ev;
    Receive(&binlog_event, &ev);
    const int type = binlog_event.event_type;
    // processing by event type
    switch(type){
        case ROTATE_EVENT:
            printf("ROTATE_EVENT\n");
            break;
        case FORMAT_DESCRIPTION_EVENT:
            printf("FORMAT_DESCRIPTION_EVENT\n");
            ParseFormatDescription(&ev);
            break;
        case TRANSACTION_PAYLOAD_EVENT:
            printf("TRANSACTION_PAYLOAD_EVENT\n");
            break;
        case TABLE_MAP_EVENT:
            printf("TABLE_MAP_EVENT\n");
            if (des_ev_)
            {
                ParseTableMap(&ev);
                // target table
                if (strncasecmp(table_.c_str(), tbl_ev_.tblname.c_str(), strlen(table_.c_str()))== 0){
                    printf("target >> %s\n", table_.c_str());
                }
            }
            break;
        case WRITE_ROWS_EVENT:
        case UPDATE_ROWS_EVENT:
        case DELETE_ROWS_EVENT:
            if (tbl_ev_.valid)
            {
                ParseRows(type, &ev, pnotify, data);
            }
            break;
        default:
            break;
    }
    return(0);
}

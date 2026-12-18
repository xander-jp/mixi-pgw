/******************************************************************************/
/*! @addtogroup mixi_pgw_ctrl_plane
    @file       driver_trilogy.c
    @brief      database driver : trilogy (mysql protocol, without mysql client library)
*******************************************************************************
*******************************************************************************
    @date       created(17/dec/2026)

    @par        Revision
    0.0.0.1
    @par        Copyright
    2017 mixi. Released Under the MIT license.
*******************************************************************************
    @par        History
    - 17/dec/2026
      -# Initial Version
******************************************************************************/
#include "db_ext.h"
#include "pgw_ext.h"

#ifndef __USESQLITE3_ON_TEST__

// result type of 1 column
#define __TRILOGY_CLMN_NUMERIC  (0)
#define __TRILOGY_CLMN_DATE     (1)
#define __TRILOGY_CLMN_DECIMAL  (2)
#define __TRILOGY_CLMN_STRING   (3)

static int  __trilogy_connect(__TRILOGY_ST_PTR p);
static void __trilogy_disconnect(__TRILOGY_ST_PTR p);
static int  __trilogy_is_lost(int rc);
static void __trilogy_save_error(__TRILOGY_ST_PTR p, int rc);
static int  __trilogy_conv_type(TRILOGY_TYPE_t e);
static void __trilogy_conv_value(int type, const trilogy_value_t* val, record_ptr rec);
static int  __trilogy_run(__TRILOGY_ST_PTR p, const char* sql, on_event_mysql_execute callback, void* userdata);
static int  __trilogy_run_once(__TRILOGY_ST_PTR p, const char* sql, on_event_mysql_execute callback, void* userdata, int* retry);

/**
 thread initialize : nothing to do \n
 *******************************************************************************
 \n
 *******************************************************************************
 @return int  0==OK,0!=error
*/
int __trilogy_thread_init(void)
{
    return (0);
}
/**
 allocate handle\n
 *******************************************************************************
 same as mysql_init(NULL), released by __trilogy_close\n
 *******************************************************************************
 @param[in]   handle    must be NULL
 @return DBPROVIDER_HANDLE  handle , NULL==error
*/
DBPROVIDER_HANDLE __trilogy_init(DBPROVIDER_HANDLE handle)
{
    __TRILOGY_ST_PTR p;
    if (handle)
    {
        return (NULL);
    }
    if ((p = (__TRILOGY_ST_PTR)malloc(sizeof(__TRILOGY_ST))) == NULL)
    {
        return (NULL);
    }
    bzero(p, sizeof(*p));
    return (p);
}
/**
 options : nothing to do \n
 *******************************************************************************
 reconnect is always enabled(1 time), see __trilogy_run\n
 *******************************************************************************
 @return int  0==OK,0!=error
*/
int __trilogy_options(DBPROVIDER_HANDLE handle, unsigned option, const void *arg)
{
    return (0);
}
/**
 connect to server\n
 *******************************************************************************
 connection parameters are saved to handle, for reconnect\n
 *******************************************************************************
 @param[in]   handle    handle
 @param[in]   host      server address
 @param[in]   user      user
 @param[in]   passwd    password
 @param[in]   db        database
 @param[in]   port      server port
 @param[in]   unix_socket   not supported
 @param[in]   clientflag    not supported
 @return DBPROVIDER_HANDLE  handle , NULL==error
*/
DBPROVIDER_HANDLE __trilogy_real_connect(DBPROVIDER_HANDLE handle,
                                         const char *host,
                                         const char *user,
                                         const char *passwd,
                                         const char *db,
                                         unsigned int port,
                                         const char *unix_socket,
                                         unsigned long clientflag)
{
    if (!handle || !host || !user)
    {
        return (NULL);
    }
    if (handle->connected || handle->host)
    {
        return (NULL);
    }
    handle->host = strdup(host);
    handle->user = strdup(user);
    handle->pswd = strdup(passwd ? passwd : "");
    handle->inst = strdup(db ? db : "");
    handle->port = port;
    if (!handle->host || !handle->user || !handle->pswd || !handle->inst)
    {
        return (NULL);
    }
    if (__trilogy_connect(handle) != OK)
    {
        return (NULL);
    }
    return (handle);
}
/**
 character set : nothing to do \n
 *******************************************************************************
 utf8 is set at connect\n
 *******************************************************************************
 @return int  0==OK,0!=error
*/
int __trilogy_set_character_set(DBPROVIDER_HANDLE handle, const char *csname)
{
    return (0);
}
/**
 execute sql, without result records\n
 *******************************************************************************
 result records are discarded when the sql returns them\n
 *******************************************************************************
 @param[in]   handle    handle
 @param[in]   sql       sql
 @return int  0==OK,0!=error
*/
int __trilogy_query(DBPROVIDER_HANDLE handle, const char *sql)
{
    if (!handle || !sql)
    {
        return (ERR);
    }
    return (__trilogy_run(handle, sql, NULL, NULL));
}
/**
 ping\n
 *******************************************************************************
 reconnect(1 time) when the connection is lost\n
 *******************************************************************************
 @param[in]   handle    handle
 @return int  0==OK,0!=error
*/
int __trilogy_ping(DBPROVIDER_HANDLE handle)
{
    int rc;
    if (!handle)
    {
        return (ERR);
    }
    if (handle->connected)
    {
        if ((rc = trilogy_ping(&handle->conn)) == TRILOGY_OK)
        {
            return (OK);
        }
        __trilogy_save_error(handle, rc);
        __trilogy_disconnect(handle);
    }
    return (__trilogy_connect(handle));
}
/**
 disconnect, release handle\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   handle    handle
*/
void __trilogy_close(DBPROVIDER_HANDLE handle)
{
    if (!handle)
    {
        return;
    }
    __trilogy_disconnect(handle);
    free(handle->host);
    free(handle->user);
    free(handle->pswd);
    free(handle->inst);
    free(handle);
}
/**
 last error message\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   handle    handle
 @return const char*  message
*/
const char *__trilogy_error(DBPROVIDER_HANDLE handle)
{
    if (!handle)
    {
        return ("invalid handle");
    }
    return (handle->errmsg);
}
/**
 last error number\n
 *******************************************************************************
 server error code, or MYSQL_ERRNO_GONE_AWAY(connection lost)\n
 *******************************************************************************
 @param[in]   handle    handle
 @return unsigned int  error number
*/
unsigned int __trilogy_errno(DBPROVIDER_HANDLE handle)
{
    if (!handle)
    {
        return (0);
    }
    return (handle->errn);
}
/**
 allocate statement handle\n
 *******************************************************************************
 released by __trilogy_stmt_close\n
 *******************************************************************************
 @param[in]   handle    handle
 @return DBPROVIDER_STMT_HANDLE  statement handle , NULL==error
*/
DBPROVIDER_STMT_HANDLE __trilogy_stmt_init(DBPROVIDER_HANDLE handle)
{
    __TRILOGY_ST_STMT_PTR p;
    if (!handle)
    {
        return (NULL);
    }
    if ((p = (__TRILOGY_ST_STMT_PTR)malloc(sizeof(__TRILOGY_ST_STMT))) == NULL)
    {
        return (NULL);
    }
    bzero(p, sizeof(*p));
    p->dbh = handle;
    return (p);
}
/**
 prepare statement\n
 *******************************************************************************
 sql is saved to statement handle(not sent to server)\n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @param[in]   query     sql, parameters are '?'
 @param[in]   length    length of sql
 @return int  0==OK,0!=error
*/
int __trilogy_stmt_prepare(DBPROVIDER_STMT_HANDLE stmt, const char *query, unsigned long length)
{
    char* sql;
    if (!stmt || !query)
    {
        return (ERR);
    }
    if ((sql = (char *)malloc(length + 1)) == NULL)
    {
        return (ERR);
    }
    memcpy(sql, query, length);
    sql[length] = '\0';
    //
    free(stmt->sql);
    free(stmt->bound);
    stmt->sql = sql;
    stmt->bound = NULL;
    return (OK);
}
/**
 release statement handle\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @return int  0==OK,0!=error
*/
int __trilogy_stmt_close(DBPROVIDER_STMT_HANDLE stmt)
{
    if (stmt)
    {
        free(stmt->sql);
        free(stmt->bound);
        free(stmt);
    }
    return (OK);
}
/**
 last error message of statement\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @return const char*  message
*/
const char *__trilogy_stmt_error(DBPROVIDER_STMT_HANDLE stmt)
{
    if (!stmt)
    {
        return ("invalid handle");
    }
    return (__trilogy_error(stmt->dbh));
}
/**
 reset statement : nothing to do \n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @return int  0==OK,0!=error
*/
int __trilogy_stmt_reset(DBPROVIDER_STMT_HANDLE stmt)
{
    return (stmt ? OK : ERR);
}
/**
 bind parameters\n
 *******************************************************************************
 '?' in sql are replaced with values, in order.\n
 supported : MYSQL_TYPE_LONGLONG only (numeric, quoting is not required)\n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @param[in]   bnd       parameters, same count as '?' in sql
 @return int  0==OK,0!=error
*/
int __trilogy_stmt_bind_param(DBPROVIDER_STMT_HANDLE stmt, DBPROVIDER_BIND *bnd)
{
    size_t n, len, pos = 0, cnt = 0, idx = 0;
    char* bound;
    //
    if (!stmt || !bnd)
    {
        return (ERR);
    }
    if (!stmt->sql)
    {
        return (ERR);
    }
    len = strlen(stmt->sql);
    for (n = 0; n < len; n++)
    {
        if (stmt->sql[n] == '?') { cnt++; }
    }
    if (cnt > MYSQL_MAXBIND)
    {
        return (ERR);
    }
    // 1 parameter : max 20 digits(unsigned 64bit), or NULL
    if ((bound = (char *)malloc(len + (cnt * 20) + 1)) == NULL)
    {
        return (ERR);
    }
    for (n = 0; n < len; n++)
    {
        if (stmt->sql[n] != '?')
        {
            bound[pos++] = stmt->sql[n];
            continue;
        }
        if (bnd[idx].is_null || !bnd[idx].buffer)
        {
            pos += sprintf(&bound[pos], "NULL");
        }
        else if (bnd[idx].buffer_type == MYSQL_TYPE_LONGLONG)
        {
            pos += sprintf(&bound[pos], "%llu", *((unsigned long long *)bnd[idx].buffer));
        }
        else
        {
            free(bound);
            return (ERR);
        }
        idx++;
    }
    bound[pos] = '\0';
    //
    free(stmt->bound);
    stmt->bound = bound;
    return (OK);
}
/**
 initialize bind regions : nothing to do \n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   bind      bind regions
 @return int  0==OK,0!=error
*/
int __trilogy_bind_init(DBPROVIDER_STBIND bind)
{
    return (0);
}
/**
 execute statement + record\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   stmt      statement handle
 @param[in]   bind      not used(result regions of mysql client)
 @param[in]   callback  every record : callback
 @param[in]   userdata  callback : user data
 @return int  0==OK,0!=error
*/
int __trilogy_execute(DBPROVIDER_STMT_HANDLE stmt, DBPROVIDER_BIND *bind, on_event_mysql_execute callback, void *userdata)
{
    if (!stmt)
    {
        return (ERR);
    }
    if (!stmt->sql || !stmt->dbh)
    {
        return (ERR);
    }
    // statement without parameters : sql as it is
    return (__trilogy_run(stmt->dbh, stmt->bound ? stmt->bound : stmt->sql, callback, userdata));
}

/**
 connect with saved parameters\n
 *******************************************************************************
 connection is without ssl : the user must be identified with mysql_native_password\n
 *******************************************************************************
 @param[in]   p         handle
 @return int  0==OK,0!=error
*/
int __trilogy_connect(__TRILOGY_ST_PTR p)
{
    trilogy_sockopt_t opt;
    int rc;
    //
    if (trilogy_init(&p->conn) != TRILOGY_OK)
    {
        snprintf(p->errmsg, sizeof(p->errmsg), "failed. trilogy_init");
        p->errn = MYSQL_ERRNO_GONE_AWAY;
        return (ERR);
    }
    memset(&opt, 0, sizeof(opt));
    opt.hostname = p->host;
    opt.port = (uint16_t)p->port;
    opt.username = p->user;
    opt.password = p->pswd;
    opt.password_len = strlen(p->pswd);
    opt.database = strlen(p->inst) ? p->inst : NULL;
    opt.encoding = TRILOGY_CHARSET_UTF8_GENERAL_CI;
    if ((rc = trilogy_connect(&p->conn, &opt)) != TRILOGY_OK)
    {
        __trilogy_save_error(p, rc);
        p->errn = MYSQL_ERRNO_GONE_AWAY;
        trilogy_free(&p->conn);
        return (ERR);
    }
    p->connected = 1;
    return (OK);
}
/**
 disconnect\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   p         handle
*/
void __trilogy_disconnect(__TRILOGY_ST_PTR p)
{
    if (p->connected)
    {
        trilogy_free(&p->conn);
        p->connected = 0;
    }
}
/**
 is connection lost\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   rc        return code of trilogy
 @return int  0!=lost
*/
int __trilogy_is_lost(int rc)
{
    return (rc == TRILOGY_CLOSED_CONNECTION || rc == TRILOGY_SYSERR || rc == TRILOGY_TIMEOUT);
}
/**
 save last error\n
 *******************************************************************************
 error message of trilogy is in packet buffer, must be copied\n
 *******************************************************************************
 @param[in]   p         handle
 @param[in]   rc        return code of trilogy
*/
void __trilogy_save_error(__TRILOGY_ST_PTR p, int rc)
{
    if (rc == TRILOGY_ERR && p->conn.error_message)
    {
        size_t len = MIN(p->conn.error_message_len, sizeof(p->errmsg) - 1);
        memcpy(p->errmsg, p->conn.error_message, len);
        p->errmsg[len] = '\0';
        p->errn = p->conn.error_code;
    }
    else
    {
        snprintf(p->errmsg, sizeof(p->errmsg), "%s", trilogy_error(rc));
        p->errn = __trilogy_is_lost(rc) ? MYSQL_ERRNO_GONE_AWAY : (unsigned)(-rc);
    }
}
/**
 round column type\n
 *******************************************************************************
 same rule as before(mysql client library)\n
 *******************************************************************************
 @param[in]   e         column type
 @return int  rounded column type
*/
int __trilogy_conv_type(TRILOGY_TYPE_t e)
{
    switch (e)
    {
    case TRILOGY_TYPE_DECIMAL:
    case TRILOGY_TYPE_TINY:
    case TRILOGY_TYPE_SHORT:
    case TRILOGY_TYPE_LONG:
    case TRILOGY_TYPE_FLOAT:
    case TRILOGY_TYPE_DOUBLE:
    case TRILOGY_TYPE_LONGLONG:
    case TRILOGY_TYPE_INT24:
    case TRILOGY_TYPE_ENUM:
        return (__TRILOGY_CLMN_NUMERIC);
    case TRILOGY_TYPE_DATE:
    case TRILOGY_TYPE_TIME:
    case TRILOGY_TYPE_DATETIME:
    case TRILOGY_TYPE_YEAR:
    case TRILOGY_TYPE_TIMESTAMP:
        return (__TRILOGY_CLMN_DATE);
    case TRILOGY_TYPE_NEWDECIMAL:
        return (__TRILOGY_CLMN_DECIMAL);
    default:
        return (__TRILOGY_CLMN_STRING);
    }
}
/**
 column value(text) -> record\n
 *******************************************************************************
 numeric : nval, flag=0\n
 date    : sval "YYYY/MM/DD hh:mm:ss", flag=(1<<31)\n
 string  : sval, flag=(1<<31)\n
 NULL    : 0 or empty string\n
 *******************************************************************************
 @param[in]   type      rounded column type
 @param[in]   val       column value
 @param[out]  rec       record
*/
void __trilogy_conv_value(int type, const trilogy_value_t* val, record_ptr rec)
{
    char    txt[64] = {0};
    size_t  len = 0;
    int     t[6] = {0};
    //
    if (!val->is_null && val->data)
    {
        len = val->data_len;
        memcpy(txt, val->data, MIN(len, sizeof(txt) - 1));
    }
    switch (type)
    {
    case __TRILOGY_CLMN_NUMERIC:
    case __TRILOGY_CLMN_DECIMAL:
        rec->flag = 0;
        rec->u.nval = (txt[0] == '-') ? (U64)strtoll(txt, NULL, 10) : strtoull(txt, NULL, 10);
        break;
    case __TRILOGY_CLMN_DATE:
        rec->flag = (1 << 31);
        if (strchr(txt, '-'))
        {
            // date, datetime, timestamp
            sscanf(txt, "%d-%d-%d %d:%d:%d", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5]);
        }
        else if (strchr(txt, ':'))
        {
            // time
            sscanf(txt, "%d:%d:%d", &t[3], &t[4], &t[5]);
        }
        else
        {
            // year
            sscanf(txt, "%d", &t[0]);
        }
        snprintf(rec->u.sval, sizeof(rec->u.sval) - 1, "%04d/%02d/%02d %02d:%02d:%02d", t[0], t[1], t[2], t[3], t[4], t[5]);
        break;
    default:
        rec->flag = (1 << 31);
        if (!val->is_null && val->data)
        {
            len = MIN(len, sizeof(rec->u.sval) - 1);
            memcpy(rec->u.sval, val->data, len);
        }
        rec->u.sval[len] = '\0';
        break;
    }
}
/**
 execute sql, reconnect and execute again(1 time) when the connection is lost\n
 *******************************************************************************
 same as MYSQL_OPT_RECONNECT of mysql client library\n
 *******************************************************************************
 @param[in]   p         handle
 @param[in]   sql       sql
 @param[in]   callback  every record : callback
 @param[in]   userdata  callback : user data
 @return int  0==OK,0!=error
*/
int __trilogy_run(__TRILOGY_ST_PTR p, const char* sql, on_event_mysql_execute callback, void* userdata)
{
    int retry = 0;
    //
    if (p->connected)
    {
        if (__trilogy_run_once(p, sql, callback, userdata, &retry) == OK)
        {
            return (OK);
        }
        if (!retry)
        {
            return (ERR);
        }
    }
    // lost before any response : reconnect, execute again(1 time).
    if (__trilogy_connect(p) != OK)
    {
        return (ERR);
    }
    return (__trilogy_run_once(p, sql, callback, userdata, &retry));
}
/**
 execute sql(1 time)\n
 *******************************************************************************
 \n
 *******************************************************************************
 @param[in]   p         handle
 @param[in]   sql       sql
 @param[in]   callback  every record : callback
 @param[in]   userdata  callback : user data
 @param[out]  retry     1 : connection is lost before any response(can be executed again)
 @return int  0==OK,0!=error
*/
int __trilogy_run_once(__TRILOGY_ST_PTR p, const char* sql, on_event_mysql_execute callback, void* userdata, int* retry)
{
    uint64_t        clmncnt = 0, n;
    U32             counter = 0;
    int             rc;
    int             type[MYSQL_MAXBIND];
    colmn_t         colmn[MYSQL_MAXBIND];
    record_t        record[MYSQL_MAXBIND];
    trilogy_value_t values[MYSQL_MAXBIND];
    trilogy_column_t column;
    //
    (*retry) = 0;
    rc = trilogy_query(&p->conn, sql, strlen(sql), &clmncnt);
    if (rc == TRILOGY_OK)
    {
        // without result records
        return (OK);
    }
    if (rc != TRILOGY_HAVE_RESULTS)
    {
        __trilogy_save_error(p, rc);
        if (rc != TRILOGY_ERR)
        {
            // not a server error : connection is not usable any more.
            __trilogy_disconnect(p);
            (*retry) = __trilogy_is_lost(rc);
        }
        return (ERR);
    }
    // from here, connection must be closed on error(remaining packets are not read)
    if (clmncnt > MYSQL_MAXBIND)
    {
        snprintf(p->errmsg, sizeof(p->errmsg), "too many columns(%u)", (unsigned)clmncnt);
        p->errn = MYSQL_ERRNO_GONE_AWAY;
        __trilogy_disconnect(p);
        return (ERR);
    }
    // column data (name is in packet buffer, must be copied before next read)
    bzero(colmn, sizeof(colmn));
    for (n = 0; n < clmncnt; n++)
    {
        if ((rc = trilogy_read_full_column(&p->conn, &column)) != TRILOGY_OK)
        {
            __trilogy_save_error(p, rc);
            __trilogy_disconnect(p);
            return (ERR);
        }
        memcpy(colmn[n].name, column.name, MIN(column.name_len, sizeof(colmn[n].name) - 1));
        type[n] = __trilogy_conv_type(column.type);
    }
    // fetch all records.
    while ((rc = trilogy_read_full_row(&p->conn, values)) == TRILOGY_OK)
    {
        if (!callback)
        {
            continue;
        }
        bzero(record, sizeof(record));
        for (n = 0; n < clmncnt; n++)
        {
            __trilogy_conv_value(type[n], &values[n], &record[n]);
        }
        // 1 record
        callback(counter, (U32)clmncnt, colmn, record, userdata);
        // ------------------- debug print ------------------
        if (PGW_LOG_LEVEL >= PGW_LOG_LEVEL_DBG)
        {
            // column information
            if (counter == 0)
            {
                printf("--------\n");
                for (n = 0; n < clmncnt; n++)
                {
                    printf("%s%s", n == 0 ? "" : "\t", colmn[n].name);
                }
                printf("\n");
                printf("--------\n");
            }
            // record
            for (n = 0; n < clmncnt; n++)
            {
                if (record[n].flag == 0)
                {
                    printf("%s%llu", n == 0 ? "" : "\t", record[n].u.nval);
                }
                else
                {
                    printf("%s%s", n == 0 ? "" : "\t", record[n].u.sval);
                }
            }
            printf("\n");
        }
        counter++;
    }
    if (rc != TRILOGY_EOF)
    {
        __trilogy_save_error(p, rc);
        __trilogy_disconnect(p);
        return (ERR);
    }
    return (OK);
}

#endif /* __USESQLITE3_ON_TEST__ */

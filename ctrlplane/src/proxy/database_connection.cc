/******************************************************************************/
/*! @addtogroup mixi_pgw_ctrl_plane_proxy
    @file       dbcon.cc
    @brief      general: database connection
*******************************************************************************
*******************************************************************************
    @date       created(10/apr/2018)
    @par        Revision
    0.0.0.1
    @par        Copyright
    2017 mixi. Released Under the MIT license.
*******************************************************************************
    @par        History
    - 10/apr/2018 
      -# Initial Version
******************************************************************************/
#include "proxy.hpp"
#include "database_config.hpp"
#include "database_connection.hpp"

// select : callback data
typedef struct select_ctx{
    OnSelect    fnc;
    void*       dat;
    int         stop;
}select_ctx_t;

// every record : callback from database driver
static RETCD on_select_record(U32 counter, U32 clmncnt, colmn_ptr col, record_ptr rec, void* udat){
    auto ctx = (select_ctx_t*)udat;
    // driver reads all records => after user callback returned !OK, remaining records are not notified.
    if (!ctx->stop && ctx->fnc(rec, clmncnt, ctx->dat) != OK){
        ctx->stop = 1;
    }
    return(OK);
}

/**
   database connection  :  constructor \n
   *******************************************************************************
   \n
   *******************************************************************************
   @param[in]     cfg  config instance
 */
DatabaseConnection::DatabaseConnection(DatabaseConfig* cfg){
    ASSERT(cfg);
    dbh_ = DBPROVIDER_INIT(NULL);
    ASSERT(dbh_);
    auto ret = DBPROVIDER_REAL_CONNECT(dbh_,
                                  cfg->Host(),
                                  cfg->User(),
                                  cfg->Pswd(),
                                  cfg->Inst(),
                                  cfg->Port(),
                                  NULL,0);
    if (!ret){
        ASSERT(!"failed. DBPROVIDER_REAL_CONNECT");
    }
    DBPROVIDER_SET_CHAR(dbh_, "utf8");
}
/**
   database connection  : destructor\n
   *******************************************************************************
   destructor\n
   *******************************************************************************
 */
DatabaseConnection::~DatabaseConnection(){
    ASSERT(dbh_);
    DBPROVIDER_CLOSE(dbh_);
}
/**
  database connection : select\n
 *******************************************************************************
 + \n
 *******************************************************************************
 @param[in]     sql    SQL string
 @param[in/out] fnc    callback
 @param[in]     dat    callback data
 @return        0/success , !=0/error
 */
int DatabaseConnection::Select(const char* sql, OnSelect fnc, void* dat){
    ASSERT(dbh_);
    ASSERT(fnc);
    select_ctx_t ctx = {fnc, dat, 0};
    auto stmt = DBPROVIDER_STMT_INIT(dbh_);
    if (!stmt){
        return(ERR);
    }
    auto ret = DBPROVIDER_STMT_PREPARE(stmt, sql, strlen(sql));
    if (!ret){
        ret = DBPROVIDER_EXECUTE(stmt, NULL, on_select_record, &ctx);
    }
    DBPROVIDER_STMT_CLOSE(stmt);
    if (ret){
        // empty
        return(ERR);
    }
    return(OK);
}
/**
  database connection : exec\n
 *******************************************************************************
 + \n
 *******************************************************************************
 @param[in]     sql    SQL string
 @return        0/success , !=0/error
 */
int DatabaseConnection::Execute(const char* sql){
    ASSERT(dbh_);
    auto ret = DBPROVIDER_QUERY(dbh_, sql);
    if (ret){
        return(ERR);
    }
    return(OK);
}

/**
  database connection : ping\n
 *******************************************************************************
 + \n
 *******************************************************************************
 @return        0/success , !=0/error
 */
int DatabaseConnection::Ping(void){
    ASSERT(dbh_);
    auto ret = DBPROVIDER_PING(dbh_);
    if (ret){
        return(ERR);
    }
    return(OK);
}



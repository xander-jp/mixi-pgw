/******************************************************************************/
/*! @addtogroup mixi_pgw_data_plane
    @file       core_counter_log_worker.cc
    @brief      counter logging worker core implemented
*******************************************************************************
	logging : \n
    receive traffic aggregate values from counter worker every 1 second.\n
    buffer records and bulk save those every 128 records\n
*******************************************************************************
    @date       created(13/feb/2018)
    @par        Revision
    0.0.0.1
    @par        Copyright
    2017 mixi. Released Under the MIT license.
*******************************************************************************
    @par        History
    - 13/feb/2018 
      -# Initial Version
******************************************************************************/
#ifdef GCC_VERSION
#undef GCC_VERSION
#endif
#include "../../inc/core.hpp"
#include "mixi_pgw_data_plane_def.hpp"
// mysql protocol : trilogy (mysql sources / mysql client libraries are not required)
extern "C" {
#include "trilogy.h"
}

using namespace MIXIPGW;


/**
   counter log worker core interface  :  constructor \n
   *******************************************************************************
   counter logging.\n
   *******************************************************************************
   @param[in]     lcore         core id
   @param[in]     dburi         databaseuri
   @param[in]     cpuid         host stack DB thread cpu - core
 */
MIXIPGW::CoreCounterLogWorker::CoreCounterLogWorker(COREID lcore, TXT dburi, COREID cpuid)
        :CoreInterface(0, 0, lcore),cpuid_(cpuid){
    PGW_LOG(RTE_LOG_INFO, "CoreCounterLogWorker::CoreCounterLogWorker(%u/%s/%u)\n", lcore, dburi,cpuid_);
    //
    dburi_ = dburi;
    transfer_count_ = 0;
    dbhandle_ = NULL;
}
/**
   counter logging worker core interface  : destructor\n
   *******************************************************************************
   destructor\n
   *******************************************************************************

 */
MIXIPGW::CoreCounterLogWorker::~CoreCounterLogWorker(){
}
/**
   get core type.\n
   *******************************************************************************
   \n
   *******************************************************************************
   @return TYPE  return core type[worker]
 */
TYPE MIXIPGW::CoreCounterLogWorker::GetType(void){
    return(TYPE::WORKER_TRANSFER);
}
/**
   object name\n
   *******************************************************************************
   \n
   *******************************************************************************
   @return TXT  object name 
 */
TXT MIXIPGW::CoreCounterLogWorker::GetObjectName(void){
    return("CoreCounterLogWorker");
}
/**
  obtain value find by key.\n
 *******************************************************************************
 override, call CoreInterface::GetN ,except KEY::OPT\n
 *******************************************************************************
 @param[in]     key   key
 @return VALUE  return value :0xffffffff=error
 */
VALUE MIXIPGW::CoreCounterLogWorker::GetN(KEY t){
    if (t == KEY::OPT){
        return(cpuid_);
    }
    return(CoreInterface::GetN(t));
}

/**
   Counter logging , connect woker core  to specific ring \n
   *******************************************************************************
   counter logging in worker core  , [TO]direction=internal specific software ring\n
   \n
   *******************************************************************************
   @param[in]     order       connection direction 
   @param[in]     ring        ring address 
   @return RETCD  0==success,0!=error
 */
RETCD MIXIPGW::CoreCounterLogWorker::SetRingAddr(ORDER order, void* ring){
    if (order == ORDER::FROM){              // from = counter -> counter log between Indicates ring 
        ring_fm_ = (struct rte_ring*)ring;
    }else if (order == ORDER::TO){          // to   = internal
        ring_to_ = (struct rte_ring*)ring;
    }else{
        rte_exit(EXIT_FAILURE, "unknown ring order.(%u)\n", order);
    }
    return(0);
}
#define DBH(h)  ((trilogy_conn_t*)h)
// last error of connection -> text
static void db_error(void* h, int rc, std::string& err){
    if (rc == TRILOGY_ERR && h && DBH(h)->error_message){
        err.assign(DBH(h)->error_message, DBH(h)->error_message_len);
    }else{
        err = trilogy_error(rc);
    }
}
// release connection.
static void db_close(void* h){
    if (h){
        trilogy_free(DBH(h));
        free(h);
    }
}
// connect to database. (without ssl : the user must be identified with mysql_native_password)
// return : connection(released by db_close), NULL==error
static void* db_connect(const std::string& dburi, std::string& err){
    char user[32] = {0};
    char pswd[32] = {0};
    char host[32] = {0};
    unsigned int port = 0;
    int rc;
    trilogy_sockopt_t opt;
    //
    parse_mysql(dburi.c_str(), user, sizeof(user)-1, pswd, sizeof(pswd)-1, host, sizeof(host)-1,&port);
    if (!user[0] || !pswd[0] || !host[0] || !port){
        err = "invalid dburi ://";
        return(NULL);
    }
    auto h = malloc(sizeof(trilogy_conn_t));
    if (!h){
        err = "malloc";
        return(NULL);
    }
    if ((rc = trilogy_init(DBH(h))) != TRILOGY_OK){
        db_error(NULL, rc, err);
        free(h);
        return(NULL);
    }
    memset(&opt, 0, sizeof(opt));
    opt.hostname = host;
    opt.username = user;
    opt.password = pswd;
    opt.password_len = strlen(pswd);
    opt.database = (char*)"mixipgw";
    opt.port = (uint16_t)port;
    opt.encoding = TRILOGY_CHARSET_UTF8_GENERAL_CI;
    if ((rc = trilogy_connect(DBH(h), &opt)) != TRILOGY_OK){
        db_error(h, rc, err);
        db_close(h);
        return(NULL);
    }
    return(h);
}
RETCD MIXIPGW::CoreCounterLogWorker::BeforeCycle(void* arg){
    std::string err;
    PGW_LOG(RTE_LOG_INFO, "CoreCounterLogWorker::BeforeCycle\n");

    if ((dbhandle_ = db_connect(dburi_, err)) == NULL){
        rte_panic("db_connect (%s : %s)\n", err.c_str(), dburi_.c_str());
    }
    return(0);
}
RETCD MIXIPGW::CoreCounterLogWorker::AfterCycle(void* arg){
    db_close(dbhandle_);
    dbhandle_ = NULL;
    return(0);
}

/**
   counter logging worker core : virtual cycle : 1 cycle\n
   *******************************************************************************
   1 batch processing, bulk + set dequeued packets to host stack buffer\n
   release mbuf after send completed\n
   *******************************************************************************
   @param[in]     arg  application instance address
   @param[in]     cnt  number of cycle
   @return RETCD  0==success,0!=error
 */
RETCD MIXIPGW::CoreCounterLogWorker::Cycle(void* arg, uint64_t* cnt){
    int n = 0;

    // debug output
    if (cnt && (*cnt) && ((*cnt) == (uint64_t)-1 || (*cnt)%(512*1024*1024)==0)){
        PGW_LOG(RTE_LOG_INFO, "performance(%p):core counter log total : %lu\n", (void*)pthread_self(), transfer_count_);
        transfer_count_ = 0;
        BurstFlush(arg);
        return(0);
    }
    /* input buffer (used main cycle processing) = input_ */
    auto nburst = rte_ring_sc_dequeue_burst(ring_fm_, (void**)input_, burst_fm_, NULL);
    if (unlikely(nburst == -ENOENT)) {
        return(0);
    }
    if (unlikely(nburst == 0)){
        return(0);
    }
    // prefetch first.
    for (n  = 0; n < PREFETCH_OFFSET && n < nburst; n++) {
        rte_prefetch0(rte_pktmbuf_mtod(input_[n], void *));
    }
    // enqueue to host stack thread while prefetching.
    for (n = 0; n < (nburst - PREFETCH_OFFSET) && nburst > PREFETCH_OFFSET; n++) {
        rte_prefetch0(rte_pktmbuf_mtod(input_[n + PREFETCH_OFFSET], void *));
        SendOrBuffer(arg, input_[n]);
    }
    // remained.
    for (; n < nburst; n++) {
        SendOrBuffer(arg, input_[n]);
    }
    return(0);
}
/**
   execute on defferent virtual core except main core.\n
   *******************************************************************************
   \n
   *******************************************************************************
   @param[in]     arg  application instance address
   @param[in]     cnt  number of cycle
   @return RETCD  0==success,0!=error
 */
RETCD MIXIPGW::CoreCounterLogWorker::VirtualCycle(void* arg,uint64_t* cnt){
    // dequeue from internal-connected ring
    /* input buffer (used internal ring) = input_int_ */
    auto nburst = rte_ring_sc_dequeue_burst(ring_to_, (void**)input_int_, burst_to_, NULL);

    // database operation is bottleneck,
    // so no compile hints are needed.
    if (nburst == -ENOENT || nburst == 0) {
        return(0);
    }

    unsigned counter = 0;
    std::string sql = "INSERT INTO traffic_log(`teid`,`used_s5`,`used_sgi`,`type`)VALUES";

    PGW_LOG(RTE_LOG_INFO, ">> to store database(%u:%p)\n", nburst, (void*)pthread_self());
    for (auto n = 0; n < nburst; n++) {
        auto payload = rte_pktmbuf_mtod(input_int_[n], void*);
        auto payload_len = rte_pktmbuf_pkt_len(input_int_[n]);
        //
        if (payload_len != sizeof(counting_t)){
            // only counter worker enqueues to this ring, size mismatch means broken invariant.
            rte_panic("invalid counting payload length.(%u != %u)\n", (unsigned)payload_len, (unsigned)sizeof(counting_t));
        }
        auto c = (counting_ptr)payload;

        // prepare Bulk Insert SQL
        for(auto m = 0;m < c->count;m++){
            char bf[128] = {0};
            uint32_t used_s5 = 0;
            uint32_t used_sgi= 0;
            // lte
            if (c->type == COUNTER_EGRESS){
                used_sgi = c->items[m].used;
            }else{
                used_s5 = c->items[m].used;
            }
            if (used_s5 || used_sgi){
                snprintf(bf, sizeof(bf) - 1,"%s(%u,%u,%u,0)",
                         counter==0?"":",",
                         (unsigned)c->items[m].key,
                         (unsigned)used_s5,
                         (unsigned)used_sgi);
                sql += bf;
                counter++;
                transfer_count_ ++;
            }
            // 3g
            used_sgi = used_s5 = 0;
            if (c->type == COUNTER_EGRESS){
                used_sgi = c->items[m].used_3g;
            }else{
                used_s5 = c->items[m].used_3g;
            }
            if (used_s5 || used_sgi){
                snprintf(bf, sizeof(bf) - 1,"%s(%u,%u,%u,1)",
                         counter==0?"":",",
                         (unsigned)c->items[m].key,
                         (unsigned)used_s5,
                         (unsigned)used_sgi);
                sql += bf;
                counter++;
                transfer_count_ ++;
            }
            // low
            used_sgi = used_s5 = 0;
            if (c->type == COUNTER_EGRESS){
                used_sgi = c->items[m].used_low;
            }else{
                used_s5 = c->items[m].used_low;
            }
            if (used_s5 || used_sgi){
                snprintf(bf, sizeof(bf) - 1,"%s(%u,%u,%u,2)",
                         counter==0?"":",",
                         (unsigned)c->items[m].key,
                         (unsigned)used_s5,
                         (unsigned)used_sgi);
                sql += bf;
                counter++;
                transfer_count_ ++;
            }
        }
        rte_pktmbuf_free(input_int_[n]);
    }
    // connection is lost before any response => reconnect, execute again(1 time).
    // (same as MYSQL_OPT_RECONNECT of mysql client library)
    for(auto retry = 0;;retry++){
        std::string err;
        uint64_t    clmncnt = 0;
        int         rc = TRILOGY_CLOSED_CONNECTION;
        if (dbhandle_){
            rc = trilogy_query(DBH(dbhandle_), sql.c_str(), sql.length(), &clmncnt);
            if (rc == TRILOGY_OK){
                break;
            }
            db_error(dbhandle_, rc, err);
            if (rc == TRILOGY_ERR){
                // server error : connection is still usable.
                PGW_LOG(RTE_LOG_ERR, "failed. query(%s/%s)\n", err.c_str(), sql.c_str());
                return(-1);
            }
            // not a server error : connection is not usable any more.
            db_close(dbhandle_);
            dbhandle_ = NULL;
        }
        if (retry == 0 && (rc == TRILOGY_CLOSED_CONNECTION || rc == TRILOGY_SYSERR || rc == TRILOGY_TIMEOUT)){
            if ((dbhandle_ = db_connect(dburi_, err)) != NULL){
                continue;
            }
        }
        PGW_LOG(RTE_LOG_ERR, "failed. query(%s/%s)\n", err.c_str(), sql.c_str());
        return(-1);
    }
    return(0);
}

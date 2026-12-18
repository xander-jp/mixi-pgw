#ifndef MIXI_PGW_DPDK_UT_COUNTER_INC_HPP
#define MIXI_PGW_DPDK_UT_COUNTER_INC_HPP

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <sys/queue.h>
#include <stdarg.h>
#include <errno.h>
#include <getopt.h>

#include <sys/stat.h>
#include <sys/types.h>

#include <netinet/in.h>
#include <linux/if.h>
#include <linux/if_tun.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <signal.h>

#include <rte_common.h>
#include <rte_log.h>
#include <rte_memory.h>
#include <rte_memcpy.h>
#include <rte_memzone.h>
#include <rte_eal.h>
#include <rte_per_lcore.h>
#include <rte_launch.h>
#include <rte_atomic.h>
#include <rte_lcore.h>
#include <rte_branch_prediction.h>
#include <rte_interrupts.h>
#include <rte_pci.h>
#include <rte_debug.h>
#include <rte_ether.h>
#include <rte_ethdev.h>
#include <rte_ring.h>
#include <rte_log.h>
#include <rte_mempool.h>
#include <rte_mbuf.h>
#include <rte_string_fns.h>
#include <rte_cycles.h>
#include <rte_malloc.h>
#include <rte_kni.h>
#include <rte_hexdump.h>

#include <assert.h>

#include "gtest/gtest.h"
#include "test_def.hpp"

#include <typeinfo>
#include <string>
#include <map>
// mysql protocol : trilogy (mysql sources / mysql client libraries are not required)
extern "C" {
#include "trilogy.h"
}

class CustomEnvironment :public ::testing::Environment {
public:
    virtual ~CustomEnvironment() {}
    virtual void SetUp() { }
    virtual void TearDown() { }
};

class Mysql {
  public:
      Mysql():dbhandle_(NULL){
        if ((state_ = Connect()) != 0){
            fprintf(stderr, "failed .Connect . (%s)\n", strerror(errno));
            exit(1);
        }
      }
      virtual ~Mysql(){ Disconnect(); }
  public:
      int Query(const char * sql){
          return (QueryValue(sql, NULL, NULL));
      }
      // execute sql. val : first column of first record, rown : count of records
      int QueryValue(const char * sql, std::string* val, uint64_t* rown){
          uint64_t clmncnt = 0, counter = 0;
          trilogy_column_t column;
          trilogy_value_t values[64];
          int rc;
          if (rown){ (*rown) = 0; }
          if (!dbhandle_){
              return (-1);
          }
          rc = trilogy_query(dbhandle_, sql, strlen(sql), &clmncnt);
          if (rc == TRILOGY_OK){
              return (0);
          }
          if (rc != TRILOGY_HAVE_RESULTS || clmncnt > 64){
              // connection is closed, except server error.
              if (rc != TRILOGY_ERR){ Disconnect(); }
              return (-1);
          }
          for(uint64_t n = 0;n < clmncnt;n++){
              if (trilogy_read_full_column(dbhandle_, &column) != TRILOGY_OK){
                  Disconnect();
                  return (-1);
              }
          }
          while ((rc = trilogy_read_full_row(dbhandle_, values)) == TRILOGY_OK){
              if (counter == 0 && val && clmncnt > 0 && !values[0].is_null && values[0].data){
                  val->assign((const char*)values[0].data, values[0].data_len);
              }
              counter++;
          }
          if (rc != TRILOGY_EOF){
              Disconnect();
              return (-1);
          }
          if (rown){ (*rown) = counter; }
          return (0);
      }
  public:
      // (without ssl : the user must be identified with mysql_native_password)
      int Connect(){
          trilogy_sockopt_t opt;
          if ((dbhandle_ = (trilogy_conn_t*)malloc(sizeof(trilogy_conn_t))) == NULL) {
              fprintf(stderr, "malloc . (%s)\n", strerror(errno));
              return (-1);
          }
          if (trilogy_init(dbhandle_) != TRILOGY_OK) {
              free(dbhandle_);
              dbhandle_ = NULL;
              return (-1);
          }
          memset(&opt, 0, sizeof(opt));
          opt.hostname = (char*)"127.0.0.1";
          opt.username = (char*)"root";
          opt.password = (char*)"develop";
          opt.password_len = strlen("develop");
          opt.database = (char*)"mixipgw";
          opt.port = 3306;
          opt.encoding = TRILOGY_CHARSET_UTF8_GENERAL_CI;
          if (trilogy_connect(dbhandle_, &opt) == TRILOGY_OK) {
              return (0);
          }
          Disconnect();
          return (-1);
      }
      void Disconnect(void){
          if (dbhandle_ != NULL) {
              trilogy_free(dbhandle_);
              free(dbhandle_);
          }
          dbhandle_ = NULL;
      }
  public:
      trilogy_conn_t *dbhandle_;
      int state_;
  };// class Mysql

#endif //MIXI_PGW_DPDK_UT_COUNTER_INC_HPP

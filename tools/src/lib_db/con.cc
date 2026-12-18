//
// Created by mixi on 2016/12/16.
//
#include "lib_db/mysql.hpp"
#include "lib/logger.hpp"
// mysql protocol : trilogy (mysql sources / mysql client libraries are not required)
extern "C" {
#include "trilogy.h"
}

using namespace MIXIPGW_TOOLS;

namespace MIXIPGW_TOOLS{
  // rounded column type
  enum { CLMN_NUMERIC = 0, CLMN_DATE, CLMN_DECIMAL, CLMN_STRING };
  // same rule as before(mysql client library)
  static int conv_type(TRILOGY_TYPE_t e){
      switch (e) {
          case TRILOGY_TYPE_DECIMAL:
          case TRILOGY_TYPE_TINY:
          case TRILOGY_TYPE_SHORT:
          case TRILOGY_TYPE_LONG:
          case TRILOGY_TYPE_FLOAT:
          case TRILOGY_TYPE_DOUBLE:
          case TRILOGY_TYPE_LONGLONG:
          case TRILOGY_TYPE_INT24:
          case TRILOGY_TYPE_ENUM:
              return (CLMN_NUMERIC);
          case TRILOGY_TYPE_DATE:
          case TRILOGY_TYPE_TIME:
          case TRILOGY_TYPE_DATETIME:
          case TRILOGY_TYPE_YEAR:
          case TRILOGY_TYPE_TIMESTAMP:
              return (CLMN_DATE);
          case TRILOGY_TYPE_NEWDECIMAL:
              return (CLMN_DECIMAL);
          default:
              return (CLMN_STRING);
      }
  }
  // column value(text) -> record. NULL : 0 or empty string
  static Record conv_value(int type, const trilogy_value_t* val){
      std::string txt;
      int t[6] = {0};
      char bf[64] = {0};
      if (!val->is_null && val->data){
          txt.assign((const char*)val->data, val->data_len);
      }
      switch (type) {
          case CLMN_NUMERIC:
              return (Record(NULL, txt[0] == '-' ? (uint64_t)strtoll(txt.c_str(), NULL, 10) : (uint64_t)strtoull(txt.c_str(), NULL, 10)));
          case CLMN_DECIMAL:
              return (Record(txt.c_str(), (uint64_t)strtoull(txt.c_str(), NULL, 10)));
          case CLMN_DATE:
              if (strchr(txt.c_str(), '-')){          // date, datetime, timestamp
                  sscanf(txt.c_str(), "%d-%d-%d %d:%d:%d", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5]);
              }else if (strchr(txt.c_str(), ':')){    // time
                  sscanf(txt.c_str(), "%d:%d:%d", &t[3], &t[4], &t[5]);
              }else{                                  // year
                  sscanf(txt.c_str(), "%d", &t[0]);
              }
              snprintf(bf, sizeof(bf) - 1, "%04d/%02d/%02d %02d:%02d:%02d", t[0], t[1], t[2], t[3], t[4], t[5]);
              return (Record(bf, 0));
          default:
              return (Record(txt.c_str(), 0));
      }
  }
  // connection is lost (not a server error)
  static bool is_lost(int rc){
      return (rc == TRILOGY_CLOSED_CONNECTION || rc == TRILOGY_SYSERR || rc == TRILOGY_TIMEOUT);
  }
  // save last error
  static void save_error(trilogy_conn_t* conn, int rc, std::string& err){
      if (rc == TRILOGY_ERR && conn->error_message){
          err.assign(conn->error_message, conn->error_message_len);
      }else{
          err = trilogy_error(rc);
      }
  }
  // execute sql(1 time). retry : connection is lost before any response(can be executed again)
  static int run_once(Mysql* con, const char* sql, onResult fnc, void* u, size_t* column_cnt, bool* retry){
      auto conn = (trilogy_conn_t*)con->dbhandle_;
      uint64_t clmncnt = 0, counter = 0;
      int rc;
      trilogy_column_t column;
      trilogy_value_t values[MysqlBind::MAXBIND];
      std::string names[MysqlBind::MAXBIND];
      int types[MysqlBind::MAXBIND];
      //
      (*retry) = false;
      con->error_.clear();
      if (column_cnt){ (*column_cnt) = 0; }
      rc = trilogy_query(conn, sql, strlen(sql), &clmncnt);
      if (rc == TRILOGY_OK){
          // without result records
          return (RETOK);
      }
      if (rc != TRILOGY_HAVE_RESULTS){
          save_error(conn, rc, con->error_);
          if (rc != TRILOGY_ERR){
              // not a server error : connection is not usable any more.
              con->Disconnect();
              (*retry) = is_lost(rc);
          }
          return (RETERR);
      }
      // from here, connection must be closed on error(remaining packets are not read)
      if (clmncnt > MysqlBind::MAXBIND){
          con->error_ = "too many columns";
          con->Disconnect();
          return (RETERR);
      }
      // column data (name is in packet buffer, must be copied before next read)
      for (uint64_t n = 0; n < clmncnt; n++){
          if ((rc = trilogy_read_full_column(conn, &column)) != TRILOGY_OK){
              save_error(conn, rc, con->error_);
              con->Disconnect();
              return (RETERR);
          }
          names[n].assign(column.name, column.name_len);
          types[n] = conv_type(column.type);
      }
      if (column_cnt){ (*column_cnt) = (size_t)clmncnt; }
      // fetch all records.
      while ((rc = trilogy_read_full_row(conn, values)) == TRILOGY_OK){
          if (!fnc){ continue; }
          RECORDS records;
          for (uint64_t n = 0; n < clmncnt; n++){
              records[names[n]] = conv_value(types[n], &values[n]);
          }
          fnc(counter, &records, u);
          counter++;
      }
      if (rc != TRILOGY_EOF){
          save_error(conn, rc, con->error_);
          con->Disconnect();
          return (RETERR);
      }
      return (RETOK);
  }

  Mysql::Mysql(MysqlCfg *cfg):dbhandle_(NULL), cfg_(cfg) {
      if ((state_ = Connect()) != 0){
          Logger::LOGERR("failed.connect(%s)", Error());
      }
  }
  Mysql::~Mysql() { Disconnect(); }
  void Mysql::Init(void) {
      // nothing to do (trilogy has no library initialize)
  }
  int Mysql::State(void) { return (state_); }
  const char *Mysql::Error(void) { return (error_.c_str()); }
  int Mysql::Query(const char *sql) { return (Run(sql, NULL, NULL, NULL)); }
  // same as MYSQL_OPT_RECONNECT of mysql client library
  int Mysql::Run(const char *sql, onResult fnc, void *u, size_t *column_cnt) {
      bool retry = false;
      if (dbhandle_ != NULL){
          if (run_once(this, sql, fnc, u, column_cnt, &retry) == RETOK){
              return (RETOK);
          }
          if (!retry){
              return (RETERR);
          }
      }
      // lost before any response : reconnect, execute again(1 time).
      if (Connect() != RETOK){
          return (RETERR);
      }
      return (run_once(this, sql, fnc, u, column_cnt, &retry));
  }
  // '?' (outside of quoted text) => bind values. string : escaped and quoted.
  int Mysql::BindSql(const std::string& sql, MysqlBindIf* bind, std::string& out) {
      size_t idx = 0;
      char quote = 0;
      out.clear();
      for (size_t n = 0; n < sql.length(); n++){
          char c = sql[n];
          if (quote){
              out += c;
              if (c == '\\' && quote != '`' && (n + 1) < sql.length()){
                  out += sql[++n];
              }else if (c == quote){
                  quote = 0;
              }
          }else if (c == '\'' || c == '"' || c == '`'){
              quote = c;
              out += c;
          }else if (c == '?'){
              bool isstr = false;
              const char* val;
              if (!bind || idx >= bind->BindCount() || (val = bind->BindValue(idx, &isstr)) == NULL){
                  error_ = "not enough bind values";
                  return (RETERR);
              }
              idx++;
              if (!isstr){
                  out += val;
                  continue;
              }
              const char* esc = NULL;
              size_t esclen = 0;
              // escape needs connection(server status : NO_BACKSLASH_ESCAPES)
              if (dbhandle_ == NULL && Connect() != RETOK){
                  return (RETERR);
              }
              if (trilogy_escape((trilogy_conn_t*)dbhandle_, val, strlen(val), &esc, &esclen) != TRILOGY_OK){
                  error_ = "failed. trilogy_escape";
                  return (RETERR);
              }
              out += '\'';
              out.append(esc, esclen);
              out += '\'';
          }else{
              out += c;
          }
      }
      return (RETOK);
  }
  int Mysql::Connect(void) {
      trilogy_sockopt_t opt;
      int rc;
      Disconnect();
      auto conn = (trilogy_conn_t*)malloc(sizeof(trilogy_conn_t));
      if (conn == NULL || trilogy_init(conn) != TRILOGY_OK) {
          Logger::LOGERR("failed.trilogy_init");
          if (conn){ free(conn); }
          return (RETERR);
      }
      // (without ssl : the user must be identified with mysql_native_password)
      memset(&opt, 0, sizeof(opt));
      opt.hostname = (char*)cfg_->host_.c_str();
      opt.username = (char*)cfg_->user_.c_str();
      opt.password = (char*)cfg_->pswd_.c_str();
      opt.password_len = cfg_->pswd_.length();
      opt.database = (char*)cfg_->inst_.c_str();
      opt.port = (uint16_t)cfg_->port_;
      opt.flags = (TRILOGY_CAPABILITIES_t)cfg_->flag_;
      opt.encoding = TRILOGY_CHARSET_UTF8_GENERAL_CI;
      if ((rc = trilogy_connect(conn, &opt)) != TRILOGY_OK) {
          save_error(conn, rc, error_);
          trilogy_free(conn);
          free(conn);
          return (RETERR);
      }
      dbhandle_ = conn;
      return (RETOK);
  }
  void Mysql::Disconnect(void) {
      if (dbhandle_ != NULL) {
          trilogy_free((trilogy_conn_t*)dbhandle_);
          free(dbhandle_);
      }
      dbhandle_ = NULL;
  }
}; // namespace MIXIPGW_TOOLS

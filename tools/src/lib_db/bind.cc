//
// Created by mixi on 2016/12/16.
//

#include "lib_db/mysql.hpp"
#include "lib/logger.hpp"

using namespace MIXIPGW_TOOLS;

namespace MIXIPGW_TOOLS{
  void MysqlBind::Clear(void){
      bindidx_= 0;
      memset(isstr_, 0, sizeof(isstr_));
      memset(data_, 0, sizeof(data_));
  }
  MysqlBind::MysqlBind(){
      Clear();
  }
  MysqlBind::MysqlBind(int64_t bind_param){ Clear();  Bind(bind_param); }
  MysqlBind::MysqlBind(uint64_t bind_param){ Clear(); Bind(bind_param); }
  MysqlBind::MysqlBind(const MysqlBind& cp){
      sql_ = cp.sql_;
      memcpy(isstr_, cp.isstr_, sizeof(isstr_));
      memcpy(data_, cp.data_, sizeof(data_));
      bindidx_ = cp.bindidx_;
  }
  MysqlBind::MysqlBind(const char *sql) {
      Clear();
      sql_ = (sql!=NULL?sql:"");
  }
  MysqlBind::~MysqlBind() {
      Clear();
  }
  size_t MysqlBind::BindCount(void) {
      return (bindidx_);
  }
  const char *MysqlBind::BindValue(size_t idx, bool *isstr) {
      if (idx >= bindidx_) { return (NULL); }
      if (isstr) { (*isstr) = isstr_[idx]; }
      return (data_[idx]);
  }
  std::string MysqlBind::Sql(void) {
      return(sql_);
  }
#ifdef __APPLE__
  void MysqlBind::Bind(int64_t u){
      Bind((uint64_t) u);
  }
#endif
  // numeric : signed 64bit (same as MYSQL_TYPE_LONGLONG without unsigned flag)
  void MysqlBind::Bind(uint64_t u){
      if (bindidx_ + 1 >= MAXBIND) { return; }
      snprintf(data_[bindidx_], MAXCOLLEN - 1, "%lld", (long long)u);
      isstr_[bindidx_] = false;
      //
      bindidx_++;
  }
  void MysqlBind::Bind(long l){
      if (bindidx_ + 1 >= MAXBIND) { return; }
      snprintf(data_[bindidx_], MAXCOLLEN - 1, "%lld", (long long)l);
      isstr_[bindidx_] = false;
      //
      bindidx_++;
  }
  void MysqlBind::Bind(const char* c){
      size_t s = 0;
      if (bindidx_ + 1 >= MAXBIND || !c) { return; }
      s = strlen(c);
      if (s >= MAXCOLLEN) {
          // not bound => statement fails with "not enough bind values". (must not overflow data_)
          Logger::LOGERR("[ERR]MysqlBind::Bind.. too long(%u) sql(%s)", (unsigned)s, sql_.c_str());
          return;
      }
      memcpy(data_[bindidx_], c, s);
      isstr_[bindidx_] = true;
      //
      bindidx_++;
  }
  void MysqlBind::Bind(std::string t){
      Bind(t.c_str());
  }
}; // namespace MIXIPGW_TOOLS

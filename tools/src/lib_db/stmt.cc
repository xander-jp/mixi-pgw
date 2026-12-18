//
// Created by mixi on 2016/12/16.
//
#include "lib_db/mysql.hpp"
#include "lib/logger.hpp"
#include "precompile.cc"

using namespace MIXIPGW_TOOLS;

namespace MIXIPGW_TOOLS{
  // statement is not prepared on server : '?' is replaced with bind values, and sql text is executed.
  void MysqlStmt::Setup(Mysql *con, MysqlBindIf *bind){
      handle_ = con;
      sql_ = bind->Sql();
      //
      while (1) {
          if (con->State() != RETOK) { break; }
          if (!prepared_only_){
              if (con->BindSql(sql_, bind, bound_) != RETOK) { break; }
          }
          state_ = RETOK;
          break;
      }
      if (state_ != RETOK){
          Logger::LOGERR("failed. conn : state : %s", con->Error());
          Logger::LOGERR("failed. conn sql: %s", sql_.c_str());
      }
  }
  MysqlStmt::MysqlStmt(Mysql *con, MysqlBindIf *bind, bool prepared_only) :
          handle_(NULL), state_(RETERR), column_cnt_(0), prepared_only_(prepared_only),local_bind_(NULL) {
      Setup(con, bind);
  }
  MysqlStmt::MysqlStmt(Mysql *con, const char* sql):
          handle_(NULL), state_(RETERR), column_cnt_(0), prepared_only_(true),local_bind_(new MysqlBind(sql)){
      Setup(con, local_bind_);
  }
  MysqlStmt::~MysqlStmt() {
      if (local_bind_ != NULL){
          delete local_bind_;
      }
      local_bind_ = NULL;
  }
  int MysqlStmt::Execute(onResult fnc, void *u, MysqlBindIf* bind) {
      if (prepared_only_ && bind){
          if (handle_->BindSql(sql_, bind, bound_) != RETOK) { return(RETERR); }
      }
      const char* sql = (bound_.empty() ? sql_.c_str() : bound_.c_str());
      if (fnc == NULL){
          if ((state_ = handle_->Run(sql, NULL, NULL, NULL)) != RETOK){
              Logger::LOGERR("MysqlStmt::execute/failed. conn :--++ state : %s", handle_->Error());
          }
          return(state_);
      }
      state_ = RETERR;
      // with callback : result columns are required (same as before)
      if (handle_->Run(sql, fnc, u, &column_cnt_) == RETOK && column_cnt_ != 0){
          state_ = RETOK;
      }
      if (state_ != RETOK){
          Logger::LOGERR("MysqlStmt::execute/failed. conn : state : %s", handle_->Error());
      }
      //
      return (RETOK);
  }
  int MysqlStmt::State(void) { return (state_); }
  //
  void MysqlStmt::Dump(ITRRECORDS i) {
      if ((i->second).type_ == Record::String || (i->second).type_ == Record::Both) {
          Logger::LOGINF("%s : %s", (i->first).c_str(), (i->second).sval_.c_str());
      } else {
          Logger::LOGINF("%s : " FMT_LLU, (i->first).c_str(), (i->second).nval_);
      }
  }
}; // namespace MIXIPGW_TOOLS

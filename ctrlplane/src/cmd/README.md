# mixi_pgw_ctrl_plane_delete_bearer


+ [home](../../../README.md)
+ [binlog](../../../binlog/README.md)
+ [ctrl plane](../../../ctrlplane/README.md)
  + [delete bearer](../../../ctrlplane/src/cmd/README.md) <<
  + [proxy](../../../ctrlplane/src/proxy/README.md)
+ [data plane](../../../dataplane/README.md)
+ [tools](../../../tools/README.md)
  + [tools sources](../../../tools/src/README.md)
  + [radius](../../../tools/src/mod/mod_radius/README.md)
  + [diameter](../../../tools/src/mod/mod_diameter/README.md)
  + [sgw-tun](../../../tools/cfg/tools/sgw_tun/README.md)


+ Request DELETE BEARER

## Dependency

+ pthread
+ libevent
+ trilogy (mysql protocol)
+ openssl (used by trilogy)

```
apt-get install libssl-dev
apt-get install libevent-dev
apt-get install libgtest-dev
```

[trilogy](https://github.com/xander-jp/trilogy) must be placed at `deps/trilogy` (see [top README](../../../README.md#dependencies)).
Its sources are built into the binary; mysql sources and `libmysqlclient` are not required.

+ `-DTRILOGY_SRC_DIR=...` : path of trilogy (default: `deps/trilogy`)
+ `-DOPENSSL_DIR=...` : path of openssl (when it is not in the default search path)
+ database user must be identified with `mysql_native_password` (connection is without ssl)

## Compile/Link

```
mkdir ./build/
cd ./build
cmake ..
make
```

## Execute

```
mixi_pgw_ctrl_plane_delete_bearer -i <1234567890> -t 10
```

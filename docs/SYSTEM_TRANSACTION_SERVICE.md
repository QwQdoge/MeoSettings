> 📚 [MeoArch 主文档 / Master Doc](https://github.com/QwQdoge/MeoArch-os-workspace/blob/main/docs/MEOARCH_MASTER.md)：全部仓库地图、操作手册、Cloudflare 清单、全部文档链接。<!-- meoarch-master -->

# Meo System Transaction Service (MeoSettings Client Note)

The canonical specification for `org.meo.SystemTransaction1` lives in [`MeoArch-os-workspace/docs/SYSTEM_TRANSACTION_SERVICE.md`](https://github.com/QwQdoge/MeoArch-os-workspace/blob/main/docs/SYSTEM_TRANSACTION_SERVICE.md).

## Current v0.1 Boundary

- `org.meo.SystemTransaction1` is currently a **read-only** `inspect` / `plan` foundation for `session-entry.login.v1`.
- Meo Settings (`SystemTransactionBackend`) must surface read-only/unavailable status honestly when the service is absent or when an operation is not yet mutable, and must not claim apply/commit/rollback support until Polkit-authorized mutating transactions are implemented in the owning service.

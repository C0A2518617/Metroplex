# Transport

The transport prototype is an aggregate pipeline: mobility demand generates
sparse passenger/freight OD flows, then network assignment routes those flows
through a compact CSR road graph and accumulates separate passenger/freight
link flows. It does not simulate vehicles or congestion; see
[`docs/TRANSPORT.md`](../../docs/TRANSPORT.md).

Future detailed traffic must consume these aggregate flows without becoming a
second authority for population, jobs, or trade.

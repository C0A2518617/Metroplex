# Transport

The transport prototype is an aggregate pipeline: mobility demand generates
sparse passenger/freight OD flows, network assignment routes those flows
through a compact CSR road graph, congestion assignment computes bounded BPR
costs, and `AggregateTransportDemand` publishes jobs-housing, accessibility,
commute burden, traffic volume, and V/C feedback. It does not simulate
individual vehicles or commuters; see
[`docs/TRANSPORT.md`](../../docs/TRANSPORT.md).

Future detailed traffic must consume these aggregate flows without becoming a
second authority for population, jobs, or trade.

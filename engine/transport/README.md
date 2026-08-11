# Transport

The first transport prototype is aggregate mobility demand. It generates sparse
passenger origin-destination and freight origin-destination flows from the
chunk aggregates and the economy interval ledger. It does not select routes,
simulate vehicles, or model congestion; see [`docs/TRANSPORT.md`](../../docs/TRANSPORT.md).

Future route assignment and vehicle simulation must consume these aggregate
flows without becoming a second authority for population, jobs, or trade.

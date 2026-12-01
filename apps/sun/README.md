# Sun and Moon

Sunrise, sunset and the moon's phase.

## Notifications

- Notifications need a known current clock within Perinkpheral OS's 2026-2100 range.
- A reminder is delivered at most once. Accepted limitation: a refused queue together
  with both receipt stores refusing the rollback through termination can lose a
  reminder.
- A failed receipt read keeps the saved notification history; the read is retried
  after the storage recovers.

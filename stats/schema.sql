-- One row per day, TrackDeck version and system: how many update checks came in.
-- Nothing that identifies a person or a computer is stored.
CREATE TABLE IF NOT EXISTS daily (
  day     TEXT    NOT NULL, -- YYYY-MM-DD, UTC
  version TEXT    NOT NULL, -- e.g. 1.3.8
  os      TEXT    NOT NULL, -- mac, windows or linux
  n       INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (day, version, os)
);

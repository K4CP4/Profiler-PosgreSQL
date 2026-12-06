-- Piłka nożna, 2NF: słowniki (kraje, pozycje, agenci, rozgrywki, stadiony, sędziowie) zapisane
-- bezpośrednio w tabelach zawodników, klubów i meczów; fakty (transfery, wartości, występy) osobno.
DROP SCHEMA IF EXISTS nf2 CASCADE;
CREATE SCHEMA nf2;
SET search_path = nf2;

CREATE TABLE clubs (
    club_id         integer PRIMARY KEY,
    name            text NOT NULL,
    short_name      text NOT NULL,
    country         text NOT NULL,
    competition_id  integer NOT NULL,
    competition_name text NOT NULL,
    competition_tier smallint NOT NULL,
    stadium_name    text NOT NULL,
    stadium_city    text NOT NULL,
    stadium_capacity integer NOT NULL,
    founded_year    smallint NOT NULL,
    squad_size      smallint NOT NULL,
    average_age     numeric(4,1) NOT NULL,
    foreigners_count smallint NOT NULL,
    national_team_players smallint NOT NULL,
    net_transfer_record numeric(12,2) NOT NULL,
    coach_name      text NOT NULL,
    coach_since     date NOT NULL,
    website         text,
    primary_color   text NOT NULL,
    last_updated    timestamp NOT NULL
);

CREATE TABLE players (
    player_id       integer PRIMARY KEY,
    first_name      text NOT NULL,
    last_name       text NOT NULL,
    birth_date      date NOT NULL,
    birth_city      text NOT NULL,
    citizenship     text NOT NULL,
    position_name   text NOT NULL,
    position_group  text NOT NULL,
    club_id         integer NOT NULL REFERENCES clubs,
    agent_name      text,
    agency          text,
    height_cm       smallint NOT NULL,
    foot            text NOT NULL,
    shirt_number    smallint,
    contract_until  date,
    on_loan         boolean NOT NULL,
    retired         boolean NOT NULL,
    current_value   numeric(12,2) NOT NULL,
    highest_value   numeric(12,2) NOT NULL,
    social_media_url text,
    image_url       text NOT NULL,
    joined_on       date NOT NULL,
    outfitter       text,
    last_updated    timestamp NOT NULL
);

CREATE TABLE market_values (
    player_id       integer NOT NULL REFERENCES players,
    valued_on       date NOT NULL,
    value_eur       numeric(12,2) NOT NULL,
    club_id         integer NOT NULL REFERENCES clubs,
    PRIMARY KEY (player_id, valued_on)
);

CREATE TABLE transfers (
    transfer_id     bigint PRIMARY KEY,
    player_id       integer NOT NULL REFERENCES players,
    from_club_id    integer NOT NULL REFERENCES clubs,
    to_club_id      integer NOT NULL REFERENCES clubs,
    transfer_date   date NOT NULL,
    season          smallint NOT NULL,
    fee_eur         numeric(12,2) NOT NULL,
    is_loan         boolean NOT NULL,
    market_value_eur numeric(12,2) NOT NULL
);

CREATE TABLE matches (
    match_id        bigint PRIMARY KEY,
    competition_id  integer NOT NULL,
    competition_name text NOT NULL,
    season          smallint NOT NULL,
    round_no        smallint NOT NULL,
    match_date      date NOT NULL,
    home_club_id    integer NOT NULL REFERENCES clubs,
    away_club_id    integer NOT NULL REFERENCES clubs,
    home_goals      smallint NOT NULL,
    away_goals      smallint NOT NULL,
    stadium_name    text NOT NULL,
    referee_name    text NOT NULL,
    attendance      integer NOT NULL
);

CREATE TABLE appearances (
    match_id        bigint NOT NULL REFERENCES matches,
    player_id       integer NOT NULL REFERENCES players,
    club_id         integer NOT NULL REFERENCES clubs,
    goals           smallint NOT NULL,
    assists         smallint NOT NULL,
    minutes_played  smallint NOT NULL,
    yellow_cards    smallint NOT NULL,
    red_cards       smallint NOT NULL,
    PRIMARY KEY (match_id, player_id)
);

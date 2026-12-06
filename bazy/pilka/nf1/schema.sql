-- Piłka nożna, 1NF: brak tabel słownikowych; dane klubu, zawodnika, rozgrywek i stadionu są
-- powtórzone w każdym wierszu faktów (transfery, wartości, mecze, występy).
DROP SCHEMA IF EXISTS nf1 CASCADE;
CREATE SCHEMA nf1;
SET search_path = nf1;

CREATE TABLE players (
    player_id       integer PRIMARY KEY,
    first_name      text NOT NULL,
    last_name       text NOT NULL,
    birth_date      date NOT NULL,
    birth_city      text NOT NULL,
    citizenship     text NOT NULL,
    position_name   text NOT NULL,
    position_group  text NOT NULL,
    agent_name      text,
    agency          text,
    club_id         integer NOT NULL,
    club_name       text NOT NULL,
    club_country    text NOT NULL,
    competition_id  integer NOT NULL,
    competition_name text NOT NULL,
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
    player_id       integer NOT NULL,
    player_name     text NOT NULL,
    position_name   text NOT NULL,
    citizenship     text NOT NULL,
    valued_on       date NOT NULL,
    value_eur       numeric(12,2) NOT NULL,
    club_id         integer NOT NULL,
    club_name       text NOT NULL,
    PRIMARY KEY (player_id, valued_on)
);

CREATE TABLE transfers (
    transfer_id     bigint PRIMARY KEY,
    player_id       integer NOT NULL,
    player_name     text NOT NULL,
    from_club_id    integer NOT NULL,
    from_club_name  text NOT NULL,
    to_club_id      integer NOT NULL,
    to_club_name    text NOT NULL,
    to_competition_id integer NOT NULL,
    to_competition_name text NOT NULL,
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
    competition_tier smallint NOT NULL,
    season          smallint NOT NULL,
    round_no        smallint NOT NULL,
    match_date      date NOT NULL,
    home_club_id    integer NOT NULL,
    home_club_name  text NOT NULL,
    home_club_country text NOT NULL,
    away_club_id    integer NOT NULL,
    away_club_name  text NOT NULL,
    home_goals      smallint NOT NULL,
    away_goals      smallint NOT NULL,
    stadium_name    text NOT NULL,
    stadium_city    text NOT NULL,
    stadium_capacity integer NOT NULL,
    referee_name    text NOT NULL,
    referee_country text NOT NULL,
    attendance      integer NOT NULL
);

CREATE TABLE appearances (
    match_id        bigint NOT NULL,
    player_id       integer NOT NULL,
    player_name     text NOT NULL,
    position_name   text NOT NULL,
    citizenship     text NOT NULL,
    club_id         integer NOT NULL,
    club_name       text NOT NULL,
    competition_id  integer NOT NULL,
    competition_name text NOT NULL,
    season          smallint NOT NULL,
    match_date      date NOT NULL,
    goals           smallint NOT NULL,
    assists         smallint NOT NULL,
    minutes_played  smallint NOT NULL,
    yellow_cards    smallint NOT NULL,
    red_cards       smallint NOT NULL,
    PRIMARY KEY (match_id, player_id)
);

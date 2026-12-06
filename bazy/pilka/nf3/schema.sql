-- Piłka nożna (replika części danych serwisu Transfermarkt), 3NF: wszystkie słowniki wydzielone.
DROP SCHEMA IF EXISTS nf3 CASCADE;
CREATE SCHEMA nf3;
SET search_path = nf3;

CREATE TABLE countries (
    country_id      integer PRIMARY KEY,
    name            text NOT NULL UNIQUE,
    confederation   text NOT NULL
);

CREATE TABLE positions (
    position_id     smallint PRIMARY KEY,
    name            text NOT NULL UNIQUE,
    position_group  text NOT NULL
);

CREATE TABLE agents (
    agent_id        integer PRIMARY KEY,
    name            text NOT NULL,
    agency          text NOT NULL
);

CREATE TABLE referees (
    referee_id      integer PRIMARY KEY,
    name            text NOT NULL,
    country_id      integer NOT NULL REFERENCES countries,
    birth_date      date NOT NULL
);

CREATE TABLE stadiums (
    stadium_id      integer PRIMARY KEY,
    name            text NOT NULL,
    city            text NOT NULL,
    country_id      integer NOT NULL REFERENCES countries,
    capacity        integer NOT NULL,
    opened_year     smallint NOT NULL,
    surface         text NOT NULL,
    has_roof        boolean NOT NULL
);

CREATE TABLE competitions (
    competition_id  integer PRIMARY KEY,
    name            text NOT NULL,
    country_id      integer NOT NULL REFERENCES countries,
    tier            smallint NOT NULL,
    competition_type text NOT NULL,
    teams_count     smallint NOT NULL,
    is_domestic     boolean NOT NULL
);

CREATE TABLE clubs (
    club_id         integer PRIMARY KEY,
    name            text NOT NULL,
    short_name      text NOT NULL,
    country_id      integer NOT NULL REFERENCES countries,
    competition_id  integer NOT NULL REFERENCES competitions,
    stadium_id      integer NOT NULL REFERENCES stadiums,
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
    citizenship_id  integer NOT NULL REFERENCES countries,
    position_id     smallint NOT NULL REFERENCES positions,
    club_id         integer NOT NULL REFERENCES clubs,
    agent_id        integer REFERENCES agents,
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
    competition_id  integer NOT NULL REFERENCES competitions,
    season          smallint NOT NULL,
    round_no        smallint NOT NULL,
    match_date      date NOT NULL,
    home_club_id    integer NOT NULL REFERENCES clubs,
    away_club_id    integer NOT NULL REFERENCES clubs,
    home_goals      smallint NOT NULL,
    away_goals      smallint NOT NULL,
    stadium_id      integer NOT NULL REFERENCES stadiums,
    referee_id      integer NOT NULL REFERENCES referees,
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

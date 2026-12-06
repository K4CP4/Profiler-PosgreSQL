-- Wariant 1NF wypełniany z danych 3NF (schemat nf3).
SET search_path = nf1;

INSERT INTO players
SELECT p.player_id, p.first_name, p.last_name, p.birth_date, p.birth_city, co.name, pos.name,
       pos.position_group, ag.name, ag.agency, p.club_id, c.name, cco.name, c.competition_id, comp.name,
       p.height_cm, p.foot, p.shirt_number, p.contract_until, p.on_loan, p.retired, p.current_value,
       p.highest_value, p.social_media_url, p.image_url, p.joined_on, p.outfitter, p.last_updated
FROM nf3.players p
JOIN nf3.countries co ON co.country_id = p.citizenship_id
JOIN nf3.positions pos ON pos.position_id = p.position_id
JOIN nf3.clubs c ON c.club_id = p.club_id
JOIN nf3.countries cco ON cco.country_id = c.country_id
JOIN nf3.competitions comp ON comp.competition_id = c.competition_id
LEFT JOIN nf3.agents ag ON ag.agent_id = p.agent_id;

INSERT INTO market_values
SELECT mv.player_id, p.first_name || ' ' || p.last_name, pos.name, co.name, mv.valued_on, mv.value_eur,
       mv.club_id, c.name
FROM nf3.market_values mv
JOIN nf3.players p ON p.player_id = mv.player_id
JOIN nf3.positions pos ON pos.position_id = p.position_id
JOIN nf3.countries co ON co.country_id = p.citizenship_id
JOIN nf3.clubs c ON c.club_id = mv.club_id;

INSERT INTO transfers
SELECT t.transfer_id, t.player_id, p.first_name || ' ' || p.last_name, t.from_club_id, fc.name,
       t.to_club_id, tc.name, tc.competition_id, comp.name, t.transfer_date, t.season, t.fee_eur,
       t.is_loan, t.market_value_eur
FROM nf3.transfers t
JOIN nf3.players p ON p.player_id = t.player_id
JOIN nf3.clubs fc ON fc.club_id = t.from_club_id
JOIN nf3.clubs tc ON tc.club_id = t.to_club_id
JOIN nf3.competitions comp ON comp.competition_id = tc.competition_id;

INSERT INTO matches
SELECT m.match_id, m.competition_id, comp.name, comp.tier, m.season, m.round_no, m.match_date,
       m.home_club_id, hc.name, hco.name, m.away_club_id, ac.name, m.home_goals, m.away_goals,
       s.name, s.city, s.capacity, r.name, rco.name, m.attendance
FROM nf3.matches m
JOIN nf3.competitions comp ON comp.competition_id = m.competition_id
JOIN nf3.clubs hc ON hc.club_id = m.home_club_id
JOIN nf3.countries hco ON hco.country_id = hc.country_id
JOIN nf3.clubs ac ON ac.club_id = m.away_club_id
JOIN nf3.stadiums s ON s.stadium_id = m.stadium_id
JOIN nf3.referees r ON r.referee_id = m.referee_id
JOIN nf3.countries rco ON rco.country_id = r.country_id;

INSERT INTO appearances
SELECT a.match_id, a.player_id, p.first_name || ' ' || p.last_name, pos.name, co.name, a.club_id, c.name,
       m.competition_id, comp.name, m.season, m.match_date, a.goals, a.assists, a.minutes_played,
       a.yellow_cards, a.red_cards
FROM nf3.appearances a
JOIN nf3.matches m ON m.match_id = a.match_id
JOIN nf3.competitions comp ON comp.competition_id = m.competition_id
JOIN nf3.players p ON p.player_id = a.player_id
JOIN nf3.positions pos ON pos.position_id = p.position_id
JOIN nf3.countries co ON co.country_id = p.citizenship_id
JOIN nf3.clubs c ON c.club_id = a.club_id;

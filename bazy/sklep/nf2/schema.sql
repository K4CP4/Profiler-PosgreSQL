-- Wariant 2NF: częściowa normalizacja.
-- Adres klienta, kategoria i dostawca produktu oraz status zamówienia są zapisane
-- bezpośrednio w tabelach (zależności przechodnie), natomiast zamówienia i ich pozycje
-- pozostają osobnymi tabelami.
DROP SCHEMA IF EXISTS nf2 CASCADE;
CREATE SCHEMA nf2;
SET search_path = nf2;

CREATE TABLE customers (
    customer_id  integer PRIMARY KEY,
    first_name   text NOT NULL,
    last_name    text NOT NULL,
    email        text NOT NULL,
    country      text NOT NULL,
    city         text NOT NULL,
    street       text NOT NULL,
    registered_at timestamp NOT NULL
);

CREATE TABLE products (
    product_id   integer PRIMARY KEY,
    category     text NOT NULL,
    supplier     text NOT NULL,
    name         text NOT NULL,
    unit_price   numeric(10,2) NOT NULL,
    stock        integer NOT NULL
);

CREATE TABLE orders (
    order_id     bigint PRIMARY KEY,
    customer_id  integer NOT NULL REFERENCES customers,
    status       text NOT NULL,
    order_date   timestamp NOT NULL
);

CREATE TABLE order_items (
    order_id     bigint NOT NULL REFERENCES orders,
    line_no      smallint NOT NULL,
    product_id   integer NOT NULL REFERENCES products,
    quantity     integer NOT NULL,
    unit_price   numeric(10,2) NOT NULL,
    PRIMARY KEY (order_id, line_no)
);

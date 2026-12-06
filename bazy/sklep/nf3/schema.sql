-- Wariant 3NF: pełna normalizacja.
-- Dane geograficzne, kategorie, dostawcy i statusy zamówień w osobnych tabelach.
DROP SCHEMA IF EXISTS nf3 CASCADE;
CREATE SCHEMA nf3;
SET search_path = nf3;

CREATE TABLE countries (
    country_id   integer PRIMARY KEY,
    name         text NOT NULL UNIQUE
);

CREATE TABLE cities (
    city_id      integer PRIMARY KEY,
    country_id   integer NOT NULL REFERENCES countries,
    name         text NOT NULL
);

CREATE TABLE customers (
    customer_id  integer PRIMARY KEY,
    first_name   text NOT NULL,
    last_name    text NOT NULL,
    email        text NOT NULL,
    city_id      integer NOT NULL REFERENCES cities,
    street       text NOT NULL,
    registered_at timestamp NOT NULL
);

CREATE TABLE categories (
    category_id  integer PRIMARY KEY,
    name         text NOT NULL UNIQUE
);

CREATE TABLE suppliers (
    supplier_id  integer PRIMARY KEY,
    name         text NOT NULL UNIQUE
);

CREATE TABLE products (
    product_id   integer PRIMARY KEY,
    category_id  integer NOT NULL REFERENCES categories,
    supplier_id  integer NOT NULL REFERENCES suppliers,
    name         text NOT NULL,
    unit_price   numeric(10,2) NOT NULL,
    stock        integer NOT NULL
);

CREATE TABLE order_statuses (
    status_id    smallint PRIMARY KEY,
    name         text NOT NULL UNIQUE
);

CREATE TABLE orders (
    order_id     bigint PRIMARY KEY,
    customer_id  integer NOT NULL REFERENCES customers,
    status_id    smallint NOT NULL REFERENCES order_statuses,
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

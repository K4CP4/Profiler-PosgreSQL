-- Wariant 1NF: tabela płaska (pełna denormalizacja).
-- Jedna szeroka tabela; każdy wiersz to jedna pozycja zamówienia wraz z kompletem
-- danych klienta, adresu, produktu, kategorii, dostawcy i statusu.
DROP SCHEMA IF EXISTS nf1 CASCADE;
CREATE SCHEMA nf1;
SET search_path = nf1;

CREATE TABLE sales (
    order_id        bigint NOT NULL,
    line_no         smallint NOT NULL,
    order_date      timestamp NOT NULL,
    order_status    text NOT NULL,
    customer_id     integer NOT NULL,
    customer_first_name text NOT NULL,
    customer_last_name  text NOT NULL,
    customer_email  text NOT NULL,
    customer_country text NOT NULL,
    customer_city   text NOT NULL,
    customer_street text NOT NULL,
    customer_registered_at timestamp NOT NULL,
    product_id      integer NOT NULL,
    product_name    text NOT NULL,
    product_category text NOT NULL,
    product_supplier text NOT NULL,
    product_stock   integer NOT NULL,
    quantity        integer NOT NULL,
    unit_price      numeric(10,2) NOT NULL,
    PRIMARY KEY (order_id, line_no)
);

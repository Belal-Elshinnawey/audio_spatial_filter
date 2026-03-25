`timescale 1ns / 1ps
module spi_slave #(
    parameter CHANNELS = 8,
    parameter BITS     = 16,
    parameter SAMPLES  = 128
)(
    input  wire        clk,
    input  wire        rst,
    input  wire        sclk,
    input  wire        cs_n,
    input  wire        mosi,
    output reg         miso,
    input  wire [7:0]  rd_data,
    output reg  [10:0] rd_addr
);
    localparam TOTAL_BYTES = CHANNELS * BITS / 8 * SAMPLES;
    reg sclk_ff1, sclk_ff2;
    reg cs_n_ff1, cs_n_ff2;
    always @(posedge clk) begin
        if (rst) begin
            sclk_ff1 <= 1'b0; sclk_ff2 <= 1'b0;
            cs_n_ff1 <= 1'b1; cs_n_ff2 <= 1'b1;
        end else begin
            sclk_ff1 <= sclk; sclk_ff2 <= sclk_ff1;
            cs_n_ff1 <= cs_n; cs_n_ff2 <= cs_n_ff1;
        end
    end
    wire sclk_falling = ~sclk_ff1 &  sclk_ff2;
    wire cs_active    = ~cs_n_ff2;


    wire cs_assert    = ~cs_n_ff1 &  cs_n_ff2; 
    wire cs_deassert  =  cs_n_ff1 & ~cs_n_ff2;  

    reg cs_assert_d1;
    always @(posedge clk) begin
        if (rst) cs_assert_d1 <= 1'b0;
        else     cs_assert_d1 <= cs_assert;
    end
    reg cs_assert_d2;
    always @(posedge clk) begin
        if (rst) cs_assert_d2 <= 1'b0;
        else     cs_assert_d2 <= cs_assert_d1;
    end
    reg cs_assert_d3;
    always @(posedge clk) begin
        if (rst) cs_assert_d3 <= 1'b0;
        else     cs_assert_d3 <= cs_assert_d2;
    end

    reg [7:0] shift_reg;
    reg [2:0] bit_cnt;
    
    always @(posedge clk) begin
        if (rst) begin
            shift_reg <= 8'h00;
            bit_cnt   <= 3'h0;
            rd_addr   <= 11'h0;
            miso      <= 1'b0;
        end else begin
            if (cs_assert) begin
                bit_cnt <= 3'h0;
                rd_addr <= 11'h0;
            end
            else if (cs_assert_d2) begin
                rd_addr <= 11'h1;
            end
            else if (cs_assert_d3) begin
                shift_reg <= rd_data;
                miso      <= rd_data[7];
            end
            else if (cs_deassert) begin
                miso    <= 1'b0;
                rd_addr <= 11'h0;
            end
            else if (cs_active && sclk_falling) begin
                shift_reg <= {shift_reg[6:0], 1'b0};
                miso      <= shift_reg[6];
                bit_cnt   <= bit_cnt + 1'b1;
                if (bit_cnt == 3'd7) begin
                    bit_cnt   <= 3'h0;
                    shift_reg <= rd_data;
                    miso      <= rd_data[7];
                    if (rd_addr < TOTAL_BYTES - 1)
                        rd_addr <= rd_addr + 1'b1;
                end
            end
        end
    end
endmodule
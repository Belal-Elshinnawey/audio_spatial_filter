`timescale 1ns / 1ps
module top(
    input  wire  CLK,
    input  wire  rst,
    output wire  sampler_en,
    output wire  ws_mirror,
    output wire  sck_mirror,
    input  wire  mosi,
    input  wire  sclk,
    input  wire  cs_n,
    output wire  miso,
    // I2S
    output wire  i2s_sck,
    output wire  i2s_ws,
    input  wire  sd0,
    input  wire  sd1,
    input  wire  sd2,
    input  wire  sd3,
    input  wire  sd4,
    input  wire  sd5,
    input  wire  sd6,
    input  wire  sd7
);
    wire audio_sampled;
    assign sampler_en = audio_sampled;

    //debug lines to scope
    assign ws_mirror = sampler_en;
    assign sck_mirror  = cs_n;

    wire [127:0] wr_data;
    wire         wr_req;
    sample_synchronizer u_sample_synchronizer (
        .clk          (CLK),
        .rst          (rst),
        .audio_sampled(audio_sampled)
    );
    i2s_master u_i2s_master (
        .clk         (CLK),
        .rst         (rst),
        .sck         (i2s_sck),
        .ws          (i2s_ws),
        .sd0         (sd0),
        .sd1         (sd1),
        .sd2         (sd2),
        .sd3         (sd3),
        .sd4         (sd4),
        .sd5         (sd5),
        .sd6         (sd6),
        .sd7         (sd7),
        .sample_data (wr_data),
        .sample_valid(wr_req)
    );

    wire [10:0] rd_addr;
    wire [7:0]  rd_data;
    data_buffer #(.BYTES(2048)) u_data_buffer (
        .clk          (CLK),
        .rst          (rst),
        .audio_sampled(audio_sampled),
        .wr_data      (wr_data),
        .wr_req       (wr_req),
        .rd_addr      (rd_addr),
        .rd_data      (rd_data)
    );
    
    spi_slave #(
        .CHANNELS(8),
        .BITS    (16),
        .SAMPLES (128)
    ) u_spi_slave (
        .clk     (CLK),
        .rst     (rst),
        .sclk    (sclk),
        .cs_n    (cs_n),
        .mosi    (mosi),
        .miso    (miso),
        .rd_data (rd_data),
        .rd_addr (rd_addr)
    );
endmodule
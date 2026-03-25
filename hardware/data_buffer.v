`timescale 1ns / 1ps
module data_buffer #(
    parameter BYTES = 2048
)(
    input  wire        clk,
    input  wire        rst,
    input  wire        audio_sampled,
    input  wire [127:0] wr_data,
    input  wire        wr_req,
    input  wire [10:0] rd_addr,
    output wire  [7:0]  rd_data
);
    reg [7:0] mem [0:BYTES*2-1]; // could be placed in bram
    
    reg audio_sampled_prev;
    always @(posedge clk) begin
        if (rst) audio_sampled_prev <= 0;
        else     audio_sampled_prev <= audio_sampled;
    end

    wire swap = audio_sampled ^ audio_sampled_prev;
    reg [$clog2(BYTES*2)-1:0] wr_base;
    reg [10:0]  wr_idx;
    reg [3:0]   wr_byte_cnt;
    reg [127:0] wr_data_latch;

    always @(posedge clk) begin
        if (rst) begin
            wr_base       <= 0;
            wr_idx        <= 0;
            wr_byte_cnt   <= 0;
            wr_data_latch <= 0;
        end else begin
            if (swap) begin
                wr_base <= audio_sampled ? BYTES : 0;
                wr_idx  <= 0;
            end else if (wr_req && wr_byte_cnt == 0) begin
                wr_data_latch              <= wr_data;
                mem[wr_base + wr_idx]      <= wr_data[7:0];
                wr_byte_cnt                <= 1;
            end else if (wr_byte_cnt != 0) begin
                mem[wr_base + wr_idx + wr_byte_cnt] <= wr_data_latch[wr_byte_cnt*8 +: 8];
                if (wr_byte_cnt == 15) begin
                    wr_byte_cnt <= 0;
                    wr_idx      <= wr_idx + 16;
                end else begin
                    wr_byte_cnt <= wr_byte_cnt + 1;
                end
            end
        end
    end

    reg rd_base;
    always @(posedge clk) begin
        if (rst) rd_base <= 1;
        else if (swap)
            rd_base <= ~audio_sampled;
    end

    reg [7:0] rd_data_r;
    reg [7:0] rd_data_rr;
    always @(posedge clk) begin
        rd_data_r  <= mem[(rd_base ? BYTES : 0) + rd_addr];
        rd_data_rr <= rd_data_r;
    end
    
    assign rd_data = rd_data_rr;
endmodule
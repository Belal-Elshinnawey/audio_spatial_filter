`timescale 1ns / 1ps
module i2s_master (
    input  wire clk,
    input  wire rst,
    output reg  sck,
    output reg  ws,
    input  wire sd0,
    input  wire sd1,
    input  wire sd2,
    input  wire sd3,
    input  wire sd4,
    input  wire sd5,
    input  wire sd6,
    input  wire sd7,

    output reg [127:0] sample_data,
    output reg         sample_valid
);
    localparam SCK_HALF = 18;
    localparam BITS     = 24;

    reg [4:0] sck_cnt;      
    reg [4:0] sck_count;    

    always @(posedge clk) begin
        if (rst) begin
            sck_cnt   <= 0;
            sck       <= 1;
            sck_count <= 0;
            ws        <= 0;
        end else begin
            if (sck_cnt == SCK_HALF - 1) begin
                sck_cnt <= 0;
                sck     <= ~sck;
                if (sck) begin
                    if (sck_count == 31) begin
                        sck_count <= 0;
                        ws        <= ~ws;
                    end else begin
                        sck_count <= sck_count + 1;
                    end
                end
            end else begin
                sck_cnt <= sck_cnt + 1;
            end
        end
    end

    reg [7:0] sd_r1, sd_r2, sd_r3;

    always @(posedge clk) begin
        sd_r1 <= {sd7, sd6, sd5, sd4, sd3, sd2, sd1, sd0};
        sd_r2 <= sd_r1;
        sd_r3 <= sd_r2;
    end

    wire [7:0] sd_maj;
    genvar g;
    generate
        for (g = 0; g < 8; g = g + 1) begin : maj
            assign sd_maj[g] = (sd_r1[g] & sd_r2[g]) |
                               (sd_r2[g] & sd_r3[g]) |
                               (sd_r1[g] & sd_r3[g]);
        end
    endgenerate

    reg sck_prev;
    always @(posedge clk) begin
        if (rst) sck_prev <= 1;
        else     sck_prev <= sck;
    end
    wire sck_rising = sck & ~sck_prev;

     reg [23:0] shift [0:7];
    reg [4:0]  bit_cnt;
    reg        ws_prev;
    reg        capturing;
    reg        skip_first;

    integer i;

    always @(posedge clk) begin
        if (rst) begin
            bit_cnt      <= 0;
            ws_prev      <= 0;
            capturing    <= 0;
            skip_first   <= 0;
            sample_valid <= 0;
            for (i = 0; i < 8; i = i + 1)
                shift[i] <= 0;
        end else begin
            ws_prev      <= ws;
            sample_valid <= 0;

            if (ws_prev == 1 && ws == 0) begin
                capturing  <= 1;
                skip_first <= 1;
                bit_cnt    <= 0;
                for (i = 0; i < 8; i = i + 1)
                    shift[i] <= 0;
            end

            if (ws_prev == 0 && ws == 1) begin
                capturing    <= 0;
                skip_first   <= 0;
                sample_valid <= 1;
                sample_data <= {
                    shift[7][23:8] + {8'b0, shift[7][7]},
                    shift[6][23:8] + {8'b0, shift[6][7]},
                    shift[5][23:8] + {8'b0, shift[5][7]},
                    shift[4][23:8] + {8'b0, shift[4][7]},
                    shift[3][23:8] + {8'b0, shift[3][7]},
                    shift[2][23:8] + {8'b0, shift[2][7]},
                    shift[1][23:8] + {8'b0, shift[1][7]},
                    shift[0][23:8] + {8'b0, shift[0][7]}
                };
            end

            // Sample SD on SCK rising edge - directly, no delay
            if (capturing && sck_rising) begin
                if (skip_first) begin
                    skip_first <= 0;
                end else if (bit_cnt < BITS) begin
                    for (i = 0; i < 8; i = i + 1)
                        shift[i] <= {shift[i][22:0], sd_maj[i]};
                    bit_cnt <= bit_cnt + 1;
                end
            end
        end
    end

endmodule
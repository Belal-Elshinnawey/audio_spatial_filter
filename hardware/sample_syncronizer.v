module sample_synchronizer(
    input  clk,
    input  rst,
    output reg audio_sampled
);
    parameter COUNTER_MAX = 294911;
    reg [19:0] counter;
    always @(posedge clk) begin
        if (rst) begin
            counter       <= 0;
            audio_sampled <= 0;
        end else begin
            if (counter >= COUNTER_MAX) begin
                counter       <= 0;
                audio_sampled <= !audio_sampled;
            end else begin
                counter       <= counter + 1;
                audio_sampled <= audio_sampled;
            end
        end
    end
endmodule
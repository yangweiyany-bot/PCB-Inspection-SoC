module image_pair_dma #(parameter FIFO_DEPTH=4, MAX_DIM=640, INFLIGHT=4, GROUPED=1)(
    input wire clk, input wire reset,
    input wire [3:0] avs_address, input wire avs_read, input wire avs_write,
    input wire [31:0] avs_writedata, input wire [3:0] avs_byteenable,
    output reg [31:0] avs_readdata, output wire irq, output wire pipeline_reset,
    output wire [31:0] avm_address, output wire avm_read,
    output wire [1:0] avm_byteenable,
    input wire avm_waitrequest, input wire [15:0] avm_readdata,
    input wire avm_readdatavalid,
    output wire [15:0] source_data, output wire source_valid,
    input wire source_ready, output wire source_startofpacket,
    output wire source_endofpacket,
    input wire perf_done,perf_cv,perf_cr,perf_ce,input wire [3:0] perf_level
);
    localparam A=$clog2(FIFO_DEPTH), D=$clog2(MAX_DIM+1), P=$clog2(MAX_DIM*MAX_DIM+1);
    reg [31:0] cfg_golden, cfg_test, cfg_timeout;
    reg [D-1:0] cfg_width, cfg_height;
    reg [31:0] golden_base, test_base, total_pixels, total_words;
    reg [31:0] output_pixels, request_count, response_count, wait_cycles;
    reg busy, done, error, aborted, timed_out, fault, irq_enable;
    // Ordered single-beat Avalon reads, fixed four-pair storage.
    // Counters advance only on handshakes; low three bits suffice at <=4 in flight.
    reg held;
    wire [2:0] outstanding=request_count[2:0]-response_count[2:0];
    wire pending=|outstanding;
    reg [2:0] reserved, max_pending;
    reg [15:0] golden [0:FIFO_DEPTH-1];
    reg [15:0] tested [0:FIFO_DEPTH-1];
    reg [A-1:0] golden_pointer;
    reg [A-1:0] read_pointer, write_pointer;
    reg [A:0] fifo_count;
    reg high_pixel;
    reg [3:0] reset_cycles;

    wire control=avs_write && avs_address==0 && avs_byteenable[0];
    wire start=control && avs_writedata[0];
    wire abort_request=control && avs_writedata[1] && busy;
    wire soft_reset=control && avs_writedata[4] && !busy;
    wire [P-1:0] configured_pixels=cfg_width*cfg_height;
    wire [31:0] rounded_bytes=({{(32-P){1'b0}},configured_pixels}+1)&32'hfffffffe;
    wire valid_config=cfg_width>=7 && cfg_width<=MAX_DIM &&
        cfg_height>=7 && cfg_height<=MAX_DIM &&
        !cfg_golden[0] && !cfg_test[0] &&
        cfg_golden>=32'h01000000 && cfg_test>=32'h01000000 &&
        cfg_golden<32'h02000000 && cfg_test<32'h02000000 &&
        rounded_bytes<=32'h02000000-cfg_golden &&
        rounded_bytes<=32'h02000000-cfg_test;
    wire start_ok=start && !busy && reset_cycles==0 && valid_config;
    // Complete groups: G0..3,T0..3. Final 1..3 words use G,T alternation.
    // One reservation from each accepted Golden read through final pixel pop.
    wire cmd_tail=!GROUPED || request_count[18:3]==total_words[17:2];
    wire rsp_tail=!GROUPED || response_count[18:3]==total_words[17:2];
    wire command_test=cmd_tail ? request_count[0] : request_count[2];
    wire response_test=rsp_tail ? response_count[0] : response_count[2];
    wire [17:0] word_index={request_count[18:3],
                         cmd_tail ? request_count[2:1] : request_count[1:0]};
    wire all_sent=request_count=={total_words[30:0],1'b0};
    wire command_valid=held || (busy && !fault && !abort_request &&
        !all_sent && outstanding<INFLIGHT && (command_test || reserved<FIFO_DEPTH));
    wire accepted_command=command_valid && !avm_waitrequest;
    wire response=avm_readdatavalid && (pending || accepted_command);
    wire push=response && response_test && !fault && !abort_request;
    wire transfer=source_valid && source_ready;
    wire pop=transfer && (high_pixel || output_pixels==total_pixels-1);
    wire bus_timeout=busy && !fault && cfg_timeout!=0 &&
        (command_valid || pending) && !accepted_command && !response &&
        wait_cycles>=cfg_timeout-1;
    wire [31:0] head={golden[read_pointer],tested[read_pointer]};

    reg [3:0] perf_index;
    wire [31:0] perf_value;
    always @(posedge clk)
        if(reset) perf_index<=0;
        else if(avs_write && avs_address==13 && avs_byteenable[0]) perf_index<=avs_writedata[3:0];
    perf8 monitor(clk,reset,soft_reset,start_ok,
        abort_request || bus_timeout || fault || error,perf_done,
        command_valid && avm_waitrequest,pending,source_valid && !source_ready,
        perf_cv,perf_cr,perf_ce,fifo_count,perf_level,perf_index,perf_value);

    assign avm_address=(command_test ? test_base : golden_base)+{13'b0,word_index,1'b0};
    assign avm_read=command_valid && !reset;
    assign avm_byteenable=2'b11;
    assign source_valid=!reset && busy && fifo_count!=0;
    assign source_data=high_pixel ? {head[31:24],head[15:8]} :
                                   {head[23:16],head[7:0]};
    assign source_startofpacket=(output_pixels==0);
    assign source_endofpacket=(output_pixels==total_pixels-1);
    assign pipeline_reset=(reset_cycles!=0);
    assign irq=irq_enable && (done || error || aborted);

    always @* begin
        avs_readdata=0;
        if (avs_read) case(avs_address)
            0: avs_readdata={28'd0,irq_enable,3'd0};
            1: avs_readdata={25'd0,timed_out,(reset_cycles!=0),pending,
                             aborted,error,done,busy};
            2: avs_readdata=cfg_golden;
            3: avs_readdata=cfg_test;
            4: avs_readdata=cfg_width;
            5: avs_readdata=cfg_height;
            6: avs_readdata=cfg_timeout;
            7: avs_readdata=output_pixels;
            8: avs_readdata=request_count;
            9: avs_readdata=response_count;
            10: avs_readdata=fifo_count;
            11: avs_readdata=32'h53353031;
            12: avs_readdata=MAX_DIM;
            13: avs_readdata=perf_value | ((perf_index==0) ? {25'd0,max_pending,4'd0} : 32'd0);
            default: avs_readdata=0;
        endcase
    end

    always @(posedge clk) begin
        if (reset || soft_reset || start_ok) begin
            golden_pointer<=0; reserved<=0; max_pending<=0;
            read_pointer<=0; write_pointer<=0; fifo_count<=0; high_pixel<=0;
        end else begin
            if (outstanding>max_pending) max_pending<=outstanding;
            case ({accepted_command && !command_test,pop})
                2'b10: reserved<=reserved+1'b1;
                2'b01: reserved<=reserved-1'b1;
                default: reserved<=reserved;
            endcase
            if (response && !response_test && !fault && !abort_request) begin
                golden[golden_pointer]<=avm_readdata;
                golden_pointer<=golden_pointer+1'b1;
            end
            if (push) begin
                tested[write_pointer]<=avm_readdata;
                write_pointer<=write_pointer+1'b1;
            end
            if (transfer) begin
                if (pop) begin read_pointer<=read_pointer+1'b1; high_pixel<=0; end
                else high_pixel<=1;
            end
            case({push,pop})
                2'b10: fifo_count<=fifo_count+1'b1;
                2'b01: fifo_count<=fifo_count-1'b1;
                default: fifo_count<=fifo_count;
            endcase
        end
    end

    always @(posedge clk) begin
        if (reset) begin
            cfg_golden<=32'h01000000; cfg_test<=32'h01100000;
            cfg_width<=256; cfg_height<=256; cfg_timeout<=50000;
            golden_base<=0; test_base<=0; total_pixels<=0; total_words<=0;
            output_pixels<=0; request_count<=0; response_count<=0;
            wait_cycles<=0; busy<=0; done<=0; error<=0; aborted<=0;
            timed_out<=0; fault<=0; irq_enable<=0;
            held<=0; reset_cycles<=0;
        end else begin
            if (reset_cycles!=0) reset_cycles<=reset_cycles-1'b1;
            if (control) begin
                irq_enable<=avs_writedata[3];
                if (avs_writedata[2] && !busy) begin
                    done<=0; error<=0; aborted<=0; timed_out<=0; fault<=0;
                end
                if (avs_writedata[4]) begin
                    if (!busy) begin reset_cycles<=8; done<=0; error<=0; aborted<=0; timed_out<=0; fault<=0; end
                    else error<=1;
                end
            end
            if (avs_write && avs_address>=2 && avs_address<=6) begin
                if (busy || avs_byteenable!=15) error<=1;
                else case(avs_address)
                    2: cfg_golden<=avs_writedata;
                    3: cfg_test<=avs_writedata;
                    4: if (avs_writedata>=7 && avs_writedata<=MAX_DIM) cfg_width<=avs_writedata[D-1:0]; else error<=1;
                    5: if (avs_writedata>=7 && avs_writedata<=MAX_DIM) cfg_height<=avs_writedata[D-1:0]; else error<=1;
                    6: cfg_timeout<=avs_writedata;
                endcase
            end
            if (start && !start_ok) error<=1;
            if (start_ok) begin
                golden_base<=cfg_golden; test_base<=cfg_test;
                total_pixels<={{(32-P){1'b0}},configured_pixels};
                total_words<=({{(32-P){1'b0}},configured_pixels}+1)>>1;
                output_pixels<=0; request_count<=0; response_count<=0;
                wait_cycles<=0; busy<=1; done<=0; error<=0; aborted<=0;
                timed_out<=0; fault<=0; held<=0;
            end else begin
                // Keep a stalled command stable across abort and timeout.
                // Drain accepted transactions before allowing soft reset.
                held<=command_valid && avm_waitrequest;
                if (accepted_command) request_count<=request_count+1'b1;
                if (response) response_count<=response_count+1'b1;
                if (avm_readdatavalid && !response) begin error<=1; fault<=1; end
                if (transfer) output_pixels<=output_pixels+1'b1;
                if (accepted_command || response || !(command_valid || pending)) wait_cycles<=0;
                else if (!fault) wait_cycles<=wait_cycles+1'b1;
                if (abort_request) begin fault<=1; aborted<=1; end
                if (bus_timeout) begin fault<=1; error<=1; timed_out<=1; end
                if (busy && !command_valid && !pending && fifo_count==0 &&
                    (fault || all_sent)) begin
                    busy<=0; done<=1;
                end
            end
        end
    end
endmodule

// Passive C3 counters. Edges (start, done] counted; done observed next edge.
// All subcounts <= total, so one saturation guard protects every accumulator.
module perf8(input clk,reset,clear,start,cancel,finish,
 input waiting,pending,stall,cv,cr,ce,
 input [2:0] level,input [3:0] results,
 input [3:0] index,output reg [31:0] value);
 reg active,valid,invalid,saturated,seen,tail;
 reg [25:0] ticks,waits,latency,blocked,bp,span,drain,full,rfull,empty;
 reg [2:0] peak;
 reg [3:0] rpeak;
 always @(posedge clk) begin
  if(reset || clear || start) begin
   active<=start && !reset && !clear;
   valid<=0;invalid<=0;saturated<=0;seen<=0;tail<=0;
   ticks<=0;waits<=0;latency<=0;blocked<=0;bp<=0;span<=0;drain<=0;
   full<=0;rfull<=0;empty<=0;peak<=0;rpeak<=0;
  end else if(active) begin
   if(cancel) begin active<=0;invalid<=1;end
   else if(finish) begin active<=0;valid<=tail;invalid<=!tail;end
   else if(&ticks) begin active<=0;saturated<=1;end
   else begin
    ticks<=ticks+1'b1;
    if(waiting) waits<=waits+1'b1;
    if(pending) latency<=latency+1'b1;
    if(stall) blocked<=blocked+1'b1;
    if(cv && !cr) bp<=bp+1'b1;
    if(cv && cr) begin seen<=1;if(ce)tail<=1;end
    if(seen || (cv && cr)) span<=span+1'b1;
    if(tail) drain<=drain+1'b1;
    if(level>peak) peak<=level;
    if(results>rpeak) rpeak<=results;
    if(level==4) full<=full+1'b1;
    if(level==0) empty<=empty+1'b1;
    if(results==8) rfull<=rfull+1'b1;
   end
  end
 end
 always @* case(index)
  0:value={16'h8a01,rpeak,1'b0,peak,4'b0,saturated,invalid,valid,active};
  1:value=ticks;
  2:value=waits;
  3:value=latency;
  4:value=blocked;
  5:value=bp;
  6:value=span;
  7:value=drain;
  8:value=full;
  9:value=rfull;
  10:value=empty;
  default:value=0;
 endcase
endmodule